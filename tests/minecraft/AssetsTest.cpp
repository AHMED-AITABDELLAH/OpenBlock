// tests/minecraft/AssetsTest.cpp — asset index parse, object store layout, virtual mapping.
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "minecraft/Assets.h"

#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;

class AssetsTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void parseIndex() {
        const QByteArray json = R"JSON({
            "objects": {
                "minecraft/sounds/random/click.ogg": {"hash": "1234567890abcdef1234567890abcdef12345678", "size": 3784},
                "pack.mcmeta": {"hash": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 100}
            },
            "virtual": true
        })JSON";
        const AssetIndex idx = AssetIndex::parse(json);
        QCOMPARE(idx.objects.size(), 2);
        QVERIFY(idx.virtualAssets);
        QVERIFY(!idx.mapToResources);
        QCOMPARE(idx.objects.value("pack.mcmeta").hash,
                 QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
        QCOMPARE(idx.objects.value("pack.mcmeta").size, 100);
    }

    void objectStoreLayout() {
        QCOMPARE(AssetIndex::objectPath(QStringLiteral("/store"),
                                        QStringLiteral("abc123def4567890abcdef1234567890abcdef12")),
                 QStringLiteral("/store/ab/abc123def4567890abcdef1234567890abcdef12"));
        QVERIFY(AssetIndex::objectUrl(QStringLiteral("abc123"))
                    .startsWith(QStringLiteral("https://resources.download.minecraft.net/ab/")));
    }

    void virtualLayoutBuilding() {
        Paths::initialize(m_dir.path());
        const QString store = Paths::assetObjectsDir();
        const QString virtualDir = m_dir.filePath("virtual-legacy");
        // Store two fake objects.
        QVERIFY(FS::atomicWrite(AssetIndex::objectPath(store, QStringLiteral("1111")),
                                QByteArray("content-one")));
        QVERIFY(FS::atomicWrite(AssetIndex::objectPath(store, QStringLiteral("2222")),
                                QByteArray("content-two")));

        AssetIndex idx;
        idx.id = QStringLiteral("legacy");
        idx.virtualAssets = true;
        idx.objects.insert(QStringLiteral("minecraft/lang/en_US.lang"), {QStringLiteral("1111"), 11});
        idx.objects.insert(QStringLiteral("pack.png"), {QStringLiteral("2222"), 12});

        QString err;
        const int mapped = AssetIndex::buildVirtualLayout(idx, store, virtualDir, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(mapped, 2);
        QCOMPARE(FS::readTextFile(virtualDir + "/minecraft/lang/en_US.lang"),
                 QStringLiteral("content-one"));
        QCOMPARE(FS::readTextFile(virtualDir + "/pack.png"), QStringLiteral("content-two"));
    }

    void missingDetection() {
        Paths::initialize(m_dir.path());
        const QString store = Paths::assetObjectsDir();
        AssetIndex idx;
        idx.objects.insert(QStringLiteral("present"), {QStringLiteral("aaaa"), 4});
        idx.objects.insert(QStringLiteral("missing"), {QStringLiteral("bbbb"), 5});
        QVERIFY(FS::atomicWrite(AssetIndex::objectPath(store, QStringLiteral("aaaa")),
                                QByteArray("okok")));  // 4 bytes, matches declared size
        const QList<QString> missing = idx.missingObjects(store);
        QCOMPARE(missing.size(), 1);
        QCOMPARE(missing.first(), QStringLiteral("bbbb"));
    }

    void malformedIndex() {
        QString err;
        QVERIFY(AssetIndex::parse(QByteArray("{"), &err).objects.isEmpty());
        QVERIFY(!err.isEmpty());
    }
};

QTEST_MAIN(AssetsTest)
#include "AssetsTest.moc"
