// tests/minecraft/VersionFileTest.cpp — parse REAL Mojang version JSONs from fixtures
// (1.7.10, 1.12.2, 1.16.5, 1.20.4, 1.20.6) covering every schema era.
#include <QtTest/QtTest>

#include "minecraft/VersionFile.h"

#include <QFile>

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;

class VersionFileTest : public QObject {
    Q_OBJECT
    QString fixture(const QString& id) const {
        const QString p = QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                          QStringLiteral("/versionjson/") + id + QStringLiteral(".json");
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly)) return {};
        return QString::fromUtf8(f.readAll());
    }

   private slots:
    void parse1204Modern() {
        const QString json = fixture("1.20.4");
        QVERIFY(!json.isEmpty());
        QString err;
        const auto vf = VersionFile::parse(json.toUtf8(), &err);
        QVERIFY2(vf.has_value(), qPrintable(err));
        QCOMPARE(vf->id, QStringLiteral("1.20.4"));
        QCOMPARE(vf->type, QStringLiteral("release"));
        QVERIFY(!vf->mainClass.isEmpty());
        QCOMPARE(vf->mainClass, QStringLiteral("net.minecraft.client.main.Main"));
        QVERIFY(vf->javaMajor >= 17);  // 1.20.4 requires Java 17
        QVERIFY(vf->assetIndex.valid());
        QVERIFY(!vf->assetIndex.id.isEmpty());
        QVERIFY(!vf->gameArgs.isEmpty());  // modern arguments
        QVERIFY(!vf->jvmArgs.isEmpty());
        QVERIFY(vf->minecraftArguments.isEmpty());  // legacy field gone
        QVERIFY(vf->clientDownload.valid());
        QVERIFY(!vf->loggingArgument.isEmpty());  // log4j config argument
        QVERIFY(vf->loggingFile.valid());
        QCOMPARE(vf->assetIndex.sha1.length(), 40);
        bool hasClassPath = false, hasLibraryPath = false, hasPlaceholders = false;
        for (const Arg& a : vf->jvmArgs) {
            if (a.value.contains(QStringLiteral("-Djava.library.path="))) hasLibraryPath = true;
            if (a.value == QStringLiteral("-cp") || a.value == QStringLiteral("-classpath"))
                hasClassPath = true;
        }
        for (const Arg& a : vf->gameArgs) {
            if (a.value.contains(u"${")) hasPlaceholders = true;
        }
        QVERIFY(hasClassPath);
        QVERIFY(hasLibraryPath);
        QVERIFY(hasPlaceholders);
    }

    void parse1710Legacy() {
        const QString json = fixture("1.7.10");
        QVERIFY(!json.isEmpty());
        const auto vf = VersionFile::parse(json.toUtf8());
        QVERIFY(vf.has_value());
        QCOMPARE(vf->id, QStringLiteral("1.7.10"));
        QCOMPARE(vf->type, QStringLiteral("release"));
        QCOMPARE(vf->javaMajor, 8);  // 1.7.10 JSON declares jre-legacy/majorVersion 8
        QVERIFY(vf->minecraftArguments.contains(QStringLiteral("--username")));
        QVERIFY(vf->gameArgs.isEmpty());  // legacy: no arguments object
        QVERIFY(vf->jvmArgs.isEmpty());
        QVERIFY(!vf->assetsId.isEmpty());  // "assets": "1.7.4"
        int nativesLibs = 0, modernDownloads = 0;
        for (const Library& lib : vf->libraries) {
            if (!lib.natives.isEmpty()) ++nativesLibs;
            if (lib.artifact.valid()) ++modernDownloads;
        }
        QVERIFY(nativesLibs > 0);
        // The v2 manifest endpoint resolves all libraries to concrete downloads.
        QVERIFY(modernDownloads > 20);
    }

    void parse1615Transitional() {
        const auto vf = VersionFile::parse(fixture("1.16.5").toUtf8());
        QVERIFY(vf.has_value());
        QVERIFY(vf->javaMajor >= 8);
        QVERIFY(!vf->gameArgs.isEmpty());
        QVERIFY(!vf->jvmArgs.isEmpty());
        int nativesLibs = 0;
        for (const Library& lib : vf->libraries)
            if (!lib.natives.isEmpty()) ++nativesLibs;
        QVERIFY(nativesLibs > 0);
    }

    void parse1206QuickPlay() {
        const auto vf = VersionFile::parse(fixture("1.20.6").toUtf8());
        QVERIFY(vf.has_value());
        QVERIFY(vf->javaMajor >= 21);  // 1.20.5+ requires Java 21
        bool hasQuickPlayRule = false;
        for (const Arg& a : vf->gameArgs) {
            for (const QJsonValue& r : a.rules) {
                const QJsonObject o = r.toObject();
                if (o.contains(u"features")) {
                    const QJsonObject f = o.value(u"features").toObject();
                    if (f.contains(QStringLiteral("is_quick_play_singleplayer")) ||
                        f.contains(QStringLiteral("is_quick_play_multiplayer")) ||
                        f.contains(QStringLiteral("is_quick_play_realms")) ||
                        f.contains(QStringLiteral("has_quick_plays_support")))
                        hasQuickPlayRule = true;
                }
            }
        }
        QVERIFY(hasQuickPlayRule);
    }

    void nativesClassifierResolution() {
        const auto vf = VersionFile::parse(fixture("1.7.10").toUtf8());
        QVERIFY(vf.has_value());
        const Library* lwjgl = nullptr;
        for (const Library& lib : vf->libraries) {
            if (lib.name.contains(QStringLiteral("lwjgl-platform"))) lwjgl = &lib;
        }
        QVERIFY(lwjgl);
        const QString cls = lwjgl->nativesClassifier(QStringLiteral("linux"));
        QCOMPARE(cls, QStringLiteral("natives-linux"));
        const DownloadInfo d = lwjgl->downloadFor(QStringLiteral("linux"));
        QVERIFY(d.valid());
        QVERIFY(d.url.contains(QStringLiteral("natives-linux")));
        QVERIFY(lwjgl->nativesClassifier(QStringLiteral("windows")) != cls);
    }

    void libraryStoragePath() {
        const auto vf = VersionFile::parse(fixture("1.20.4").toUtf8());
        QVERIFY(vf.has_value());
        int checked = 0;
        for (const Library& lib : vf->libraries) {
            if (!lib.artifact.valid()) continue;
            const QString path = lib.storagePath();
            QVERIFY(!path.startsWith(u'/'));
            QVERIFY(path.contains(lib.coords.artifact));
            QVERIFY(path.contains(lib.coords.version));
            if (++checked >= 10) break;
        }
        QVERIFY(checked >= 10);
    }

    void malformedJsonDoesNotCrash() {
        QString err;
        const auto bad = VersionFile::parse(QByteArray("{ not json"), &err);
        QVERIFY(!bad.has_value());
        QVERIFY(!err.isEmpty());
        const auto empty = VersionFile::parse(QByteArray("[]"), &err);
        QVERIFY(!empty.has_value());
        const auto sparse = VersionFile::parse(QByteArray("{\"id\":\"x\"}"), &err);
        QVERIFY(sparse.has_value());
        QCOMPARE(sparse->id, QStringLiteral("x"));
        QVERIFY(sparse->libraries.isEmpty());
        const auto skiplib = VersionFile::parse(
            QByteArray("{\"id\":\"x\",\"libraries\":[{\"foo\":1},{\"name\":\"a:b:1\"}]}"));
        QVERIFY(skiplib.has_value());
        QCOMPARE(skiplib->libraries.size(), 1);
    }

    void patchMerge() {
        VersionFile base;
        base.id = QStringLiteral("1.20.4");
        base.mainClass = QStringLiteral("net.minecraft.client.main.Main");
        base.javaMajor = 17;
        Library baseLib;
        baseLib.name = "com.mojang:brigadier:1.0.18";
        baseLib.coords = MavenKoordinate::fromString("com.mojang:brigadier:1.0.18");
        base.libraries << baseLib;
        Arg usernameArg;
        usernameArg.value = QStringLiteral("--username");
        base.gameArgs << usernameArg;

        VersionFile patch;
        patch.id = QStringLiteral("fabricloader");
        patch.mainClass = QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient");
        Library patchLib;
        patchLib.name = "org.ow2.asm:asm:9.6";
        patchLib.coords = MavenKoordinate::fromString("org.ow2.asm:asm:9.6");
        patch.libraries << patchLib;
        Library upgraded;
        upgraded.name = "com.mojang:brigadier:1.1.0";
        upgraded.coords = MavenKoordinate::fromString("com.mojang:brigadier:1.1.0");
        patch.libraries << upgraded;
        patch.tweakers << QStringLiteral("net.fabricmc.loader.impl.game.minecraft.Hooks");

        base.applyPatch(patch);
        QCOMPARE(base.mainClass,
                 QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient"));
        // The merged file keeps the BASE version id (patches are components, not
        // replacements — the client jar must stay the vanilla one).
        QCOMPARE(base.id, QStringLiteral("1.20.4"));
        QCOMPARE(base.libraries.size(), 2);  // brigadier replaced (same name), asm added
        // brigadier was replaced with the upgraded coordinates (order: patch order wins).
        bool hasUpgraded = false, hasOld = false;
        for (const Library& l : base.libraries) {
            if (l.name.startsWith(QStringLiteral("com.mojang:brigadier"))) {
                if (l.coords.version == QStringLiteral("1.1.0")) hasUpgraded = true;
                if (l.coords.version == QStringLiteral("1.0.18")) hasOld = true;
            }
        }
        QVERIFY(hasUpgraded);
        QVERIFY(!hasOld);
        QCOMPARE(base.tweakers.size(), 1);
        QCOMPARE(base.gameArgs.size(), 1);  // preserved
    }
};

QTEST_MAIN(VersionFileTest)
#include "VersionFileTest.moc"
