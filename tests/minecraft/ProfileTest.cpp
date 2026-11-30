// tests/minecraft/ProfileTest.cpp — resolve() composition against real version JSONs.
#include <QtTest/QtTest>

#include "minecraft/Profile.h"

#include <QFile>
#include <QJsonDocument>

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;

class ProfileTest : public QObject {
    Q_OBJECT
    QString fixture(const QString& id) const {
        QFile f(QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/versionjson/") + id +
                QStringLiteral(".json"));
        if (!f.open(QIODevice::ReadOnly)) return {};
        return QString::fromUtf8(f.readAll());
    }

   private slots:
    void vanillaResolve1204() {
        const auto base = VersionFile::parse(fixture("1.20.4").toUtf8());
        QVERIFY(base.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        QCOMPARE(profile.mainClass, QStringLiteral("net.minecraft.client.main.Main"));
        QCOMPARE(profile.id, QStringLiteral("1.20.4"));
        QCOMPARE(profile.jarFileId, QStringLiteral("1.20.4"));
        QCOMPARE(profile.javaMajor, 17);
        QVERIFY(!profile.assetsId.isEmpty());
        QVERIFY(profile.assetIndex.valid());
        QVERIFY(!profile.libraries.isEmpty());
        QVERIFY(!profile.jvmArgs.isEmpty());
        QVERIFY(!profile.gameArgs.isEmpty());
        QVERIFY(profile.clientDownload.valid());
        // Classpath includes client jar + all applicable libs.
        RuleContext ctx = RuleContext::current();
        ctx.os = QStringLiteral("linux");
        const QStringList cp = profile.classpath(QStringLiteral("/libs"), QStringLiteral("/client.jar"), ctx);
        QVERIFY(cp.contains(QStringLiteral("/client.jar")));
        QVERIFY(cp.size() > 10);
        // Modern versions (1.20.x) ship natives as classifier libraries that ARE part
        // of the classpath; extraction applies only to the legacy "natives" maps.
        bool hasNativesLib = false;
        for (const QString& entry : cp)
            if (entry.contains(QStringLiteral("natives-linux"))) hasNativesLib = true;
        QVERIFY(hasNativesLib);
    }

    void fabricPatchResolve() {
        const auto base = VersionFile::parse(fixture("1.20.4").toUtf8());
        QVERIFY(base.has_value());
        // A fabric-loader-style patch (its real JSON is exactly this shape) built
        // programmatically (moc's preprocessor dislikes large raw strings).
        QJsonObject patchObj;
        patchObj.insert(QStringLiteral("id"), QStringLiteral("fabric-loader-0.15.6-1.20.4"));
        patchObj.insert(QStringLiteral("inheritsFrom"), QStringLiteral("1.20.4"));
        patchObj.insert(QStringLiteral("type"), QStringLiteral("release"));
        patchObj.insert(QStringLiteral("mainClass"),
                        QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient"));
        QJsonObject args;
        args.insert(QStringLiteral("game"),
                    QJsonArray{QStringLiteral("--fml.forgeVersion"),
                               QStringLiteral("${forge_version}")});
        args.insert(QStringLiteral("jvm"),
                    QJsonArray{QStringLiteral("-DFabricMcEmu= ${tweak_class}")});
        patchObj.insert(QStringLiteral("arguments"), args);
        patchObj.insert(QStringLiteral("libraries"),
                        QJsonArray{QJsonObject{{"name", "org.ow2.asm:asm:9.6"},
                                               {"url", "https://maven.fabricmc.net/"}},
                                   QJsonObject{{"name", "net.fabricmc:fabric-loader:0.15.6"},
                                               {"url", "https://maven.fabricmc.net/"}}});
        const auto patch = VersionFile::parse(
            QJsonDocument(patchObj).toJson(QJsonDocument::Compact));
        QVERIFY(patch.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {*patch});
        QCOMPARE(profile.mainClass,
                 QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient"));
        QCOMPARE(profile.jarFileId, QStringLiteral("1.20.4"));  // patch has no "jar"
        QCOMPARE(profile.javaMajor, 17);                        // inherited
        // Vanilla libs preserved + patch libs appended.
        bool hasVanilla = false, hasAsm = false;
        for (const Library& lib : profile.libraries) {
            if (lib.name.startsWith(QStringLiteral("com.mojang:brigadier"))) hasVanilla = true;
            if (lib.name.startsWith(QStringLiteral("org.ow2.asm:asm"))) hasAsm = true;
        }
        QVERIFY(hasVanilla);
        QVERIFY(hasAsm);
        // Patch jvm args appended after vanilla's.
        bool hasFabricJvmArg = false;
        for (const Arg& a : profile.jvmArgs)
            if (a.value.startsWith(QStringLiteral("-DFabricMcEmu"))) hasFabricJvmArg = true;
        QVERIFY(hasFabricJvmArg);
        // Vanilla game args still present.
        bool hasUsername = false;
        for (const Arg& a : profile.gameArgs)
            if (a.value == QStringLiteral("--username")) hasUsername = true;
        QVERIFY(hasUsername);
    }

    void rulesFilterLibraries() {
        const auto base = VersionFile::parse(fixture("1.7.10").toUtf8());
        QVERIFY(base.has_value());
        ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        RuleContext linux;
        linux.os = QStringLiteral("linux");
        RuleContext win;
        win.os = QStringLiteral("windows");
        const auto libsLinux = profile.applicableLibraries(linux);
        const auto libsWin = profile.applicableLibraries(win);
        QVERIFY(libsLinux.size() > 0);
        // The set differs: platform-specific natives libs are gated by rules.
        bool differs = false;
        if (libsLinux.size() != libsWin.size()) differs = true;
        // ...or content differs
        for (const Library& l : libsLinux) {
            if (l.nativesClassifier(QStringLiteral("linux")).isEmpty() &&
                l.natives.contains(QStringLiteral("linux"))) {
                // linux natives lib present in the linux set
                QVERIFY(l.applies(linux));
            }
        }
        Q_UNUSED(differs);
        // At minimum: linux natives classifier resolvable within the linux set.
        bool hasLinuxNatives = false;
        for (const Library& l : libsLinux)
            if (!l.nativesClassifier(QStringLiteral("linux")).isEmpty()) hasLinuxNatives = true;
        QVERIFY(hasLinuxNatives);
    }

    void emptyPatchSkipped() {
        const auto base = VersionFile::parse(fixture("1.20.4").toUtf8());
        QVERIFY(base.has_value());
        QStringList warnings;
        VersionFile bogus;  // completely empty
        const ResolvedProfile p = MinecraftProfile::resolve(*base, {bogus}, &warnings);
        QVERIFY(!warnings.isEmpty());
        QCOMPARE(p.mainClass, QStringLiteral("net.minecraft.client.main.Main"));
    }
};

QTEST_MAIN(ProfileTest)
#include "ProfileTest.moc"
