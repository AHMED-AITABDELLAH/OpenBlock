// tests/minecraft/InstanceListTest.cpp — dedicated CRUD/persistence tests for
// InstanceList + Instance metadata (audit gap: module previously only covered
// indirectly by OfflineHardeningTest).
#include <QtTest/QtTest>

#include <QSignalSpy>
#include <QTemporaryDir>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "minecraft/Instance.h"
#include "minecraft/InstanceList.h"

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;

class InstanceListTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_tmp;

   private slots:
    void initTestCase() {
        QVERIFY(m_tmp.isValid());
        Paths::initialize(m_tmp.path());
        Minecraft::SetAppSettings(nullptr);
    }

    void createAndFolders();
    void metadataRoundTrip();
    void duplicateRenameRemove();
    void groupsAndPlayTime();
};

void InstanceListTest::createAndFolders() {
    Minecraft::InstanceList list;
    QString err;
    Minecraft::Instance* inst = list.create(QStringLiteral("il-a"), QStringLiteral("1.20.4"),
                                            QStringLiteral("Audit A"), &err);
    QVERIFY2(inst, qPrintable(err));
    QCOMPARE(list.count(), 1);
    QCOMPARE(inst->folderName(), QStringLiteral("il-a"));
    QCOMPARE(inst->id(), QStringLiteral("1.20.4"));
    QCOMPARE(inst->name(), QStringLiteral("Audit A"));
    QVERIFY(QDir(inst->minecraftDir()).exists());
    QVERIFY(QDir(inst->modsDir()).exists());
    QVERIFY(QDir(inst->savesDir()).exists());
    QVERIFY(QDir(inst->logsDir()).exists());
    // Duplicate folder name must fail cleanly (nullptr + error).
    Minecraft::Instance* dup = list.create(QStringLiteral("il-a"), QStringLiteral("1.20.4"),
                                           QStringLiteral("dupe"), &err);
    QVERIFY(!dup);
    QVERIFY(!err.isEmpty());
    QCOMPARE(list.count(), 1);
}

void InstanceListTest::metadataRoundTrip() {
    Minecraft::InstanceList list;
    QString err;
    Minecraft::Instance* inst = list.create(QStringLiteral("il-b"), QStringLiteral("1.20.4"),
                                            QStringLiteral("Audit B"), &err);
    QVERIFY2(inst, qPrintable(err));
    inst->setNotes(QStringLiteral("hello notes"));
    inst->setTags({QStringLiteral("survival"), QStringLiteral("test")});
    inst->setIconKey(QStringLiteral("grass"));
    QVERIFY(inst->saveMetadata());  // setters mark dirty; persist explicitly

    // Reload from disk through a fresh list.
    Minecraft::InstanceList reloaded;
    reloaded.load();
    Minecraft::Instance* again = reloaded.instanceByFolderName(QStringLiteral("il-b"));
    QVERIFY(again);
    QCOMPARE(again->name(), QStringLiteral("Audit B"));
    QCOMPARE(again->notes(), QStringLiteral("hello notes"));
    QCOMPARE(again->tags().join(u','), QStringLiteral("survival,test"));
    QCOMPARE(again->iconKey(), QStringLiteral("grass"));
}

void InstanceListTest::duplicateRenameRemove() {
    Minecraft::InstanceList list;
    QString err;
    QVERIFY2(list.create(QStringLiteral("il-c"), QStringLiteral("1.20.4"),
                         QStringLiteral("Audit C"), &err),
             qPrintable(err));
    QSignalSpy addedSpy(&list, &Minecraft::InstanceList::instanceAdded);
    QVERIFY(list.duplicate(QStringLiteral("il-c"), QStringLiteral("il-c2"), &err));
    QCOMPARE(addedSpy.count(), 0);  // duplicate() does not emit added (load() does)
    QVERIFY(list.instanceByFolderName(QStringLiteral("il-c2")));

    QVERIFY(list.rename(QStringLiteral("il-c2"), QStringLiteral("il-c3"), &err));
    QVERIFY(!list.instanceByFolderName(QStringLiteral("il-c2")));
    QVERIFY(list.instanceByFolderName(QStringLiteral("il-c3")));

    QSignalSpy removedSpy(&list, &Minecraft::InstanceList::instanceRemoved);
    QVERIFY(list.remove(QStringLiteral("il-c3"), &err));
    QCOMPARE(removedSpy.count(), 1);
    QVERIFY(!list.instanceByFolderName(QStringLiteral("il-c3")));
    QVERIFY(!QDir(Paths::instancesDir() + QStringLiteral("/il-c3")).exists());
}

void InstanceListTest::groupsAndPlayTime() {
    Minecraft::InstanceList list;
    QString err;
    Minecraft::Instance* a = list.create(QStringLiteral("il-d"), QStringLiteral("1.20.4"),
                                         QStringLiteral("Audit D"), &err);
    QVERIFY2(a, qPrintable(err));
    QVERIFY2(list.create(QStringLiteral("il-e"), QStringLiteral("1.16.5"),
                         QStringLiteral("Audit E"), &err),
             qPrintable(err));
    // NOTE: create() refreshes the list and invalidates earlier pointers.
    a = list.instanceByFolderName(QStringLiteral("il-d"));
    Minecraft::Instance* b = list.instanceByFolderName(QStringLiteral("il-e"));
    QVERIFY(a && b);

    QVERIFY(list.setGroup(QStringLiteral("il-d"), QStringLiteral("Packs")));
    QCOMPARE(a->group(), QStringLiteral("Packs"));
    QCOMPARE(list.groups(), QStringList{QStringLiteral("Packs")});
    QVERIFY(list.setGroup(QStringLiteral("il-e"), QStringLiteral("")));
    QCOMPARE(b->group(), QString());

    a->addPlayTime(90);
    QVERIFY(a->saveMetadata());  // persist play time (addPlayTime only marks dirty)
    b->addPlayTime(30);
    QVERIFY(b->saveMetadata());
    QCOMPARE(a->totalPlayTimeSeconds(), qint64(90));
    QCOMPARE(list.totalPlayTimeSeconds(), qint64(120));
    QVERIFY(a->lastPlayed().isValid());

    // Play time + group survive a reload.
    Minecraft::InstanceList reloaded;
    reloaded.load();
    Minecraft::Instance* ra = reloaded.instanceByFolderName(QStringLiteral("il-d"));
    QVERIFY(ra);
    QCOMPARE(ra->group(), QStringLiteral("Packs"));
    QCOMPARE(ra->totalPlayTimeSeconds(), qint64(90));
}

QTEST_MAIN(InstanceListTest)
#include "InstanceListTest.moc"
