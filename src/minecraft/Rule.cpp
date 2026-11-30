// minecraft/Rule.cpp
#include "Rule.h"

#include <QFileInfo>
#include <QProcessEnvironment>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace OpenBlock::Minecraft {

RuleContext RuleContext::current(bool demoMode, bool customResolution,
                                 const QStringList& extraFeatures) {
    RuleContext ctx;
#ifdef Q_OS_WIN
    ctx.os = QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    ctx.os = QStringLiteral("osx");
#else
    ctx.os = QStringLiteral("linux");
#endif
    // Architecture: prefer the runtime-provided os.arch (set by callers that know the
    // selected JVM); fall back to the build target.
    ctx.osArch = QStringLiteral("x86_64");
#if defined(Q_PROCESSOR_X86_32)
    ctx.osArch = QStringLiteral("x86");
#endif
    if (demoMode) ctx.features << QStringLiteral("is_demo_user");
    if (customResolution) ctx.features << QStringLiteral("has_custom_resolution");
    ctx.features += extraFeatures;
    return ctx;
}

bool Rule::matches(const RuleContext& ctx) const {
    if (!osName.isEmpty() && osName != ctx.os) return false;
    if (!osArch.isEmpty() && osArch != ctx.osArch) return false;
    for (const QString& f : requiredFeatures) {
        if (!ctx.featureEnabled(f)) return false;
    }
    return true;
}

Rule Rule::parse(const QJsonObject& obj) {
    Rule r;
    r.action = obj.value(u"action").toString();
    if (obj.contains(u"os") && obj.value(u"os").isObject()) {
        const QJsonObject os = obj.value(u"os").toObject();
        r.osName = os.value(u"name").toString();
        r.osArch = os.value(u"arch").toString();
    } else if (obj.contains(u"os") && obj.value(u"os").isString()) {
        r.osName = obj.value(u"os").toString();  // legacy single-string form
    }
    if (obj.contains(u"features") && obj.value(u"features").isObject()) {
        const QJsonObject features = obj.value(u"features").toObject();
        for (auto it = features.begin(); it != features.end(); ++it) {
            if (it.value().toBool()) r.requiredFeatures << it.key();
        }
    }
    return r;
}

bool Rule::evaluate(const QJsonArray& rules, const RuleContext& ctx) {
    if (rules.isEmpty()) return true;  // no rules = always allow
    bool result = true;
    for (const QJsonValue& v : rules) {
        if (!v.isObject()) continue;
        const Rule r = Rule::parse(v.toObject());
        if (r.matches(ctx)) result = (r.action == u"allow");
    }
    return result;
}

bool Rule::evaluateForArgs(const QJsonArray& rules, const RuleContext& ctx) {
    if (rules.isEmpty()) return true;  // unconditional arg
    bool matched = false;
    bool result = true;
    for (const QJsonValue& v : rules) {
        if (!v.isObject()) continue;
        const Rule r = Rule::parse(v.toObject());
        if (r.matches(ctx)) {
            matched = true;
            result = (r.action == u"allow");
        }
    }
    return matched && result;
}

}  // namespace OpenBlock::Minecraft
