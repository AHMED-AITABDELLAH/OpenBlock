// tests/minecraft/RuleTest.cpp — Mojang rule semantics.
#include <QtTest/QtTest>

#include "minecraft/Rule.h"

using namespace OpenBlock::Minecraft;

class RuleTest : public QObject {
    Q_OBJECT
   private slots:
    void emptyRulesAlwaysApply() {
        RuleContext ctx = RuleContext::current();
        ctx.os = QStringLiteral("linux");
        QVERIFY(Rule::evaluate(QJsonArray(), ctx));
    }

    void osRuleMatch() {
        RuleContext ctx = RuleContext::current();
        ctx.os = QStringLiteral("linux");
        QJsonArray rules{
            QJsonObject{{"action", "allow"}, {"os", QJsonObject{{"name", "linux"}}}}};
        QVERIFY(Rule::evaluate(rules, ctx));
        QJsonArray deny{QJsonObject{{"action", "disallow"},
                                    {"os", QJsonObject{{"name", "linux"}}}}};
        QVERIFY(!Rule::evaluate(deny, ctx));
        // Windows rule on linux context: no match -> default allow.
        QJsonArray win{QJsonObject{{"action", "disallow"},
                                   {"os", QJsonObject{{"name", "windows"}}}}};
        QVERIFY(Rule::evaluate(win, ctx));
    }

    void lastMatchingRuleWins() {
        RuleContext ctx = RuleContext::current();
        ctx.os = QStringLiteral("windows");
        QJsonArray rules{
            QJsonObject{{"action", "disallow"}},  // matches everything
            QJsonObject{{"action", "allow"}, {"os", QJsonObject{{"name", "windows"}}}}};
        QVERIFY(Rule::evaluate(rules, ctx));  // last matching = allow

        QJsonArray reversed{
            QJsonObject{{"action", "allow"}},
            QJsonObject{{"action", "disallow"}, {"os", QJsonObject{{"name", "windows"}}}}};
        QVERIFY(!Rule::evaluate(reversed, ctx));
    }

    void featureRules() {
        RuleContext ctx = RuleContext::current();
        ctx.features << QStringLiteral("has_custom_resolution");
        QJsonArray rules{
            QJsonObject{{"action", "allow"},
                        {"features", QJsonObject{{"has_custom_resolution", true}}}}};
        QVERIFY(Rule::evaluate(rules, ctx));
        // Missing feature -> rule doesn't match -> allow (default).
        QJsonArray demo{
            QJsonObject{{"action", "allow"}, {"features", QJsonObject{{"is_demo_user", true}}}}};
        QVERIFY(Rule::evaluate(demo, ctx));
    }

    void archRule() {
        RuleContext ctx = RuleContext::current();
        ctx.os = QStringLiteral("linux");
        ctx.osArch = QStringLiteral("x86");
        QJsonArray rules{QJsonObject{{"action", "allow"},
                                     {"os", QJsonObject{{"name", "linux"}, {"arch", "x86"}}}}};
        QVERIFY(Rule::evaluate(rules, ctx));
        // An allow-rule that does NOT match still evaluates allow (Mojang default);
        // libraries with such rules are gated by the caller negating: disallow-form.
        QJsonArray disallow64{QJsonObject{{"action", "disallow"},
                                          {"os", QJsonObject{{"arch", "x86_64"}}}}};
        QVERIFY(Rule::evaluate(disallow64, ctx));  // no match on x86 → default allow
        RuleContext ctx64;
        ctx64.os = QStringLiteral("linux");
        ctx64.osArch = QStringLiteral("x86_64");
        QVERIFY(!Rule::evaluate(disallow64, ctx64));  // matches → disallow
    }

    void currentContextNames() {
        RuleContext ctx = RuleContext::current(true, false);
#ifdef Q_OS_LINUX
        QCOMPARE(ctx.os, QStringLiteral("linux"));
#endif
        QVERIFY(ctx.features.contains(QStringLiteral("is_demo_user")));
    }
};

QTEST_MAIN(RuleTest)
#include "RuleTest.moc"
