// tests/nbt/NBTTest.cpp — NBT reader/writer against a Python-generated reference
// blob (all tag types) + servers.dat-shaped fixture + round-trip.
#include <QtTest/QtTest>

#include "nbt/NBT.h"

#include <QFile>

using namespace OpenBlock::NBT;

class NBTTest : public QObject {
    Q_OBJECT
    QByteArray fixture(const QString& name) const {
        QFile f(QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/nbt/") + name);
        if (!f.open(QIODevice::ReadOnly)) return {};
        return f.readAll();
    }

   private slots:
    void parseAllTagTypes() {
        const QByteArray raw = fixture("reference.nbt");
        QVERIFY(!raw.isEmpty());
        const TagPtr root = Reader::parse(raw);
        QVERIFY(root);
        QCOMPARE(root->type, TagType::Compound);
        QCOMPARE(root->child("TestByte")->asLong(), qint64(42));
        QCOMPARE(root->child("TestShort")->asLong(), qint64(-7));
        QCOMPARE(root->child("TestInt")->asLong(), qint64(123456));
        QCOMPARE(root->child("TestLong")->asLong(), qint64(1) << 40);
        QCOMPARE(root->child("TestDouble")->asDouble(), 2.718281828);
        QCOMPARE(root->child("TestString")->asString(), QStringLiteral("hello ünïcode"));
        QCOMPARE(root->child("TestByteArray")->bytes, QByteArray("\x01\x02\x03\x04", 4));
        // List of ints.
        const TagPtr list = root->child("TestList");
        QVERIFY(list->isList());
        QCOMPARE(list->listElementType, TagType::Int);
        QCOMPARE(list->list.size(), 3);
        QCOMPARE(list->list[1]->asLong(), qint64(20));
        // Nested compound.
        const TagPtr compound = root->child("TestCompound");
        QVERIFY(compound->isCompound());
        QCOMPARE(compound->child("Inner")->asString(), QStringLiteral("nested"));
        QCOMPARE(compound->child("Flag")->asLong(), qint64(1));
        // IntArray / LongArray.
        QCOMPARE(root->child("TestIntArray")->bytes.size(), 3 * 4);
        QCOMPARE(root->child("TestLongArray")->bytes.size(), 2 * 8);
        // Nested list of list of strings.
        const TagPtr nested = root->child("TestNestedList");
        QCOMPARE(nested->list.size(), 1);
        QCOMPARE(nested->list.first()->list.size(), 2);
        QCOMPARE(nested->list.first()->list[1]->asString(), QStringLiteral("b"));
    }

    void parseGzipFixture() {
        const QByteArray gz = fixture("reference.nbt.gz");
        QVERIFY(!gz.isEmpty());
        QVERIFY(gz[0] == char(0x1f) && gz[1] == char(0x8b));  // gzip magic
        const TagPtr root = Reader::parseGzip(gz);
        QVERIFY(root);
        QCOMPARE(root->child("TestString")->asString(), QStringLiteral("hello ünïcode"));
    }

    void roundTrip() {
        // Parse the reference, re-serialize, and verify parse->write is idempotent
        // (compound child order is QHash-dependent, so byte-identity with the
        // Python-generated original is not required — semantic equality is).
        const QByteArray raw = fixture("reference.nbt");
        const TagPtr root = Reader::parse(raw);
        QVERIFY(root);
        const QByteArray again = Writer::write(QString(), root);
        const TagPtr reparsed = Reader::parse(again);
        QVERIFY(reparsed);
        const QByteArray again2 = Writer::write(QString(), reparsed);
        QCOMPARE(again2, again);  // stable serialization
        QCOMPARE(reparsed->child("TestLong")->asLong(), qint64(1) << 40);
        // Gzip round-trip.
        const TagPtr root2 = Reader::parseGzip(Writer::writeGzip(QString(), root));
        QVERIFY(root2);
        QCOMPARE(root2->child("TestInt")->asLong(), qint64(123456));
    }

    void malformedDataFails() {
        QVERIFY(Reader::parse(QByteArray()) == nullptr);
        QVERIFY(Reader::parse(QByteArray("xx")) == nullptr);
        // Wrong root type.
        QByteArray bad;
        bad += char(TagType::Int);
        bad += char(0); bad += char(0);
        bad += char(1); bad += char(2); bad += char(3); bad += char(4);
        QVERIFY(Reader::parse(bad) == nullptr);
        // Truncated compound.
        QByteArray trunc = fixture("reference.nbt").left(40);
        QVERIFY(Reader::parse(trunc) == nullptr);
    }

    void serversDatFixture() {
        const QByteArray gz = fixture("servers.dat");
        QVERIFY(!gz.isEmpty());
        const TagPtr root = Reader::parseGzip(gz);
        QVERIFY(root);
        const TagPtr servers = root->child("servers");
        QVERIFY(servers->isList());
        QCOMPARE(servers->list.size(), 2);
        QCOMPARE(servers->list[0]->child("name")->asString(), QStringLiteral("Test Server"));
        QCOMPARE(servers->list[0]->child("ip")->asString(),
                 QStringLiteral("mc.example.com:25565"));
        QCOMPARE(servers->list[1]->child("ip")->asString(),
                 QStringLiteral("play.example.org"));
    }
};

QTEST_MAIN(NBTTest)
#include "NBTTest.moc"
