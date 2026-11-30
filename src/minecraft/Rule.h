// minecraft/Rule.h — Mojang conditional rule engine (os / arch / features).
#pragma once

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QJsonArray>

namespace OpenBlock::Minecraft {

/// Evaluation context for rules (operating system, architecture, launch features).
struct RuleContext {
    QString os;        // "windows" | "linux" | "osx" (Mojang naming)
    QString osArch;    // "x86" for 32-bit, "x86_64" otherwise
    QStringList features;  // active feature names (is_demo_user, has_custom_resolution,
                           // quick_play_*, has_quick_packs_support, ...)
    bool featureEnabled(const QString& name) const { return features.contains(name); }

    static RuleContext current(bool demoMode = false, bool customResolution = false,
                               const QStringList& extraFeatures = {});
};

/// A single Mojang rule ("allow"/"disallow" with optional os/features conditions).
struct Rule {
    QString action;                       // "allow" or "disallow"
    QString osName;                       // empty = any os
    QString osArch;                       // empty = any arch
    QStringList requiredFeatures;         // all must be enabled

    /// Whether this rule's conditions match the context (os + features).
    bool matches(const RuleContext& ctx) const;
    /// Parse one rule object from JSON.
    static Rule parse(const QJsonObject& obj);

    /// Evaluate an array of rules with Mojang semantics: rules that do not match are
    /// ignored; the action of the LAST matching rule wins; no matching rule => allow.
    /// Used for LIBRARIES (default include).
    static bool evaluate(const QJsonArray& rules, const RuleContext& ctx);

    /// Evaluation for conditional ARGUMENTS (vanilla launcher behaviour): an arg with
    /// rules that match nothing is EXCLUDED (e.g. --demo without demo mode,
    /// -XstartOnFirstThread off macOS). No rules at all => include.
    static bool evaluateForArgs(const QJsonArray& rules, const RuleContext& ctx);
};

}  // namespace OpenBlock::Minecraft
