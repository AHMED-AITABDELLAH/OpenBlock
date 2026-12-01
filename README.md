# OpenBlock Launcher

An open-source (GPL-3.0) desktop launcher for Minecraft: Java Edition, matching
Prism Launcher's features and workflow — with first-class **offline support**:

1. **Offline accounts** — play with just a username (UUID v3 of
   `OfflinePlayer:<name>`, vanilla-compatible). Works on a fresh install with
   zero other accounts.
2. **Offline operation** — after the initial download everything works with no
   network: cached manifests/version JSONs, stale-while-error HTTP cache, a
   global "Force offline mode", and air-gap instance bundles.

Mojang assets are **never bundled** — everything downloads at runtime from
official endpoints (`piston-meta.mojang.com`, `libraries.minecraft.net`,
`resources.download.minecraft.net`). Offline accounts work only in singleplayer,
LAN, and servers with `online-mode=false`; no authentication is bypassed.

## Building

```bash
# Debian/Ubuntu (CI preset): needs qt6-base-dev qt6-tools-dev qt6-svg-dev
#   libgl1-mesa-dev ninja-build zlib1g-dev
cmake --preset linux-ci
cmake --build build/linux-ci -j$(nproc)

# Tests (offscreen):
QT_QPA_PLATFORM=offscreen ctest --test-dir build/linux-ci --output-on-failure
```

Windows (Ninja + Qt 6 via aqt) and macOS (Homebrew Qt) use the `windows-ci` /
`macos-ci` presets. The app name is one CMake variable:
`-DOPENBLOCK_APP_NAME="YourName"`.

## Layout

```
src/core/        Paths (portable mode), Settings (JSON+migrations), Logging,
                 Task system, Crypto (ChaCha20-Poly1305, offline UUID), zip
src/net/         NetJob/NetRequest: ETag cache, SHA-1 validation, retries,
                 mirror fallback, stale-while-error, forced-offline
src/minecraft/   version JSON parser (all eras), rules engine, profile
                 composition, manifest, assets, instances, downloader
src/launch/      command builder, preflight/update/natives pipeline, process
src/java/        JVM discovery/compat/Adoptium runtime downloads
src/accounts/    offline + Microsoft accounts, keychain, MSAClient
src/modplatform/ Modrinth v2, CurseForge, pack import/export, loaders, Forge
                 installer processors
src/nbt/         NBT reader/writer (worlds, servers.dat)
src/crash/       crash analyzer with suggestions
src/skin/        local Yggdrasil skin server (offline skins via authlib-injector)
src/ui/          Qt Widgets: main window, console, dialogs, themes, i18n
tests/           24 Qt Test suites (see docs/FEATURE_AUDIT.md)
```

## Milestones

See `docs/FEATURE_AUDIT.md` for the feature → code/test/gap mapping and
`STATUS.md` (repo root) for the verified-state report. Git history follows
the M0–M14 milestone plan with conventional commits.

## License

GPL-3.0 — see LICENSE. Original code; Prism's source/branding was not copied
(feature/UX parity only).
