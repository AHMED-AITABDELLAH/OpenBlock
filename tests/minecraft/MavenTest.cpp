// tests/minecraft/MavenTest.cpp
#include <QtTest/QtTest>

#include "minecraft/Maven.h"

using namespace OpenBlock::Minecraft;

class MavenTest : public QObject {
    Q_OBJECT
   private slots:
    void parseCoordinates() {
        const auto k = MavenKoordinate::fromString("com.mojang:brigadier:1.0.18");
        QVERIFY(k.isValid());
        QCOMPARE(k.group, QStringLiteral("com.mojang"));
        QCOMPARE(k.artifact, QStringLiteral("brigadier"));
        QCOMPARE(k.version, QStringLiteral("1.0.18"));
        QVERIFY(k.classifier.isEmpty());
    }

    void parseWithClassifier() {
        const auto k = MavenKoordinate::fromString("org.lwjgl:lwjgl:3.2.2:natives-linux");
        QVERIFY(k.isValid());
        QCOMPARE(k.classifier, QStringLiteral("natives-linux"));
        QCOMPARE(k.toString(), QStringLiteral("org.lwjgl:lwjgl:3.2.2:natives-linux"));
    }

    void invalidInputs() {
        QVERIFY(!MavenKoordinate::fromString("a:b").isValid());
        QVERIFY(!MavenKoordinate::fromString("").isValid());
        QVERIFY(!MavenKoordinate::fromString("a:b:c:d:e").isValid());
    }

    void pathComposition() {
        const auto k = MavenKoordinate::fromString("net.minecraft:client:1.20.4");
        QCOMPARE(k.path(), QStringLiteral("net/minecraft/client/1.20.4/client-1.20.4.jar"));
        const auto c = MavenKoordinate::fromString("org.lwjgl:lwjgl:3.3.1:natives-linux");
        QCOMPARE(c.path(),
                 QStringLiteral("org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1-natives-linux.jar"));
        QCOMPARE(c.path(".pom"), QStringLiteral("org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1-natives-linux.pom"));
    }
};

QTEST_MAIN(MavenTest)
#include "MavenTest.moc"
