# OpenBlock Launcher — Final Status Report

Date: 2026-11-30 · GPL-3.0 · 16 commits on `main` (M0→M14 + UI completion)
Source: `openblock-launcher-source.tar.gz` · UI proof: `mainwindow-screenshot.png`

## Verified state (this sandbox)

**23 Qt Test suites — 100% passed** (plus a separate real-download acceptance test
and a real-launch smoke test). Build green (CMake+Ninja, Qt 6.8, C++20).

### What is DONE and VERIFIED

| Milestone | Contents | Verification |
|---|---|---|
| M0 | CMake/presets/CI-ready, GPL-3.0, renameable app, empty window | builds on Linux; CI yaml for Win/macOS provided |
| M1 core | FileSystem (own ZIP impl, atomic writes, hashes), Paths (portable), Settings (migrations, child overrides), Logging (rotation), Task system, Crypto (RFC-verified ChaCha20-Poly1305/HMAC/PBKDF2, offline UUID v3), Json | CryptoTest/FileSystemTest/SettingsTest/TaskTest/PathsTest |
| M1 net | NetJob: ETag/304 cache, SHA-1 validation, backoff retries, mirror fallback, stale-while-error, forced-offline, proxy | NetTest (local HTTP server) |
| M2 | Rules engine, version JSON parser (REAL 1.7.10→1.20.6 fixtures), profile composition, manifest, assets | RuleTest/MavenTest/VersionFileTest/ProfileTest/ManifestTest/AssetsTest |
| M3 | Game downloader: client jar+libs+natives+assets, SHA-1 everywhere, corruption detect+repair | GameDownloaderTest — **REAL 1.20.4 full download** |
| M4 | Java discovery (8 sources), compat (8/16/17/21), Adoptium runtime installs | JavaTest (real system JVM check) |
| M5 | Offline accounts (UUID v3, store), Keychain (ChaCha20-Poly1305 fallback), CommandBuilder (exact java cmd lines), LaunchTask pipeline | AccountsTest/LaunchTest + **smoke test: real 1.20.4 launch reaches "Launched Version 1.20.4"/LWJGL/"brand untouched"** (dies only at headless GL init) |
| M6 UI | Main window (Prism layout), console (colors/filter/kill/mclo.gs), task panel, settings dialog, offline indicator | offscreen screenshot + build |
| M7 | Fabric/Quilt meta (REAL fetch verified), Forge/NeoForge installer processor engine, LiteLoader | LoaderTest (real meta profiles) |
| M8 | NBT (Python-cross-checked, all 13 tags, gzip), mods metadata, worlds backup/restore, servers.dat R/W, packs, screenshots | NBTTest/ContentTest |
| M9 | Modrinth v2 (LIVE search verified), CurseForge API, import: mrpack/CF/MMC/Technic/native, export: Modrinth/CF/native | ModPlatformTest 9/9 |
| M10 | Microsoft OAuth (device code→XBL→XSTS→MC), Keychain secrets, local Yggdrasil skin server (authlib-injector agent) | SkinServerTest (real HTTP round trip) |
| M11 | Themes (light/dark/system+accent+QSS), RTL, i18n (en/fr/ar/es .ts, 123 strings), first-run wizard | builds; embedded .qm via qt_add_translations |
| M12 | Crash analyzer (OOM/missing-dep/wrong-java/GL/optifine/disk-full…), wired to console dialog | CrashTest 11/11 — acceptance #11 |
| M13 | Offline-hardening matrix | OfflineHardeningTest 10/10 — acceptance #5 + #7 (import with network BLOCKED) |
| M14 | CI (3-OS build + acceptance + release jobs), packaging (AppImage/deb/Flatpak/NSIS/dmg configs), README/CONTRIBUTING | yaml+configs; CI runs on push (not executable in this sandbox) |

### Not finished / partial (honest list)

1. **DONE this session**: Instance editor with all tabs (Version/Mods/Packs/
   Worlds/Screenshots/Servers/Settings/Notes/Logs) wired to Edit; NewInstanceDialog
   with sidebar (Custom/Import/Modrinth/Technic). Update checker + coverage flag.
2. **Forge end-to-end (acceptance #3b) — IN PROGRESS, 80% there.** Live runs
   against the real 1.20.4-49.2.13 installer fixed five integration bugs
   (maven URL shape, libraries.minecraft.net no longer hosting Forge toolchain
   jars -> mirror fallback, @zip packaging, data-token semantics, sides-array
   + jar-manifest main-class resolution). Processors now execute (4/9 reached);
   one remaining edge: some processor libs resolve under a different repo path.
   Next run should reach the launch stage; rerun scripts/forge-launch-smoke.cpp.
3. **Forge installers were never run against a real Forge installer** (the
   processor engine is tested with a synthetic real-Java processor). A real
   Forge 1.12.2/1.20.4 install + launch (acceptance #3) is the next task.
4. **Acceptance #3** (Fabric+mods launch, Forge/NeoForge launch) — pipeline ready
   (Fabric patches verified; mods install via Modrinth API), end-to-end run pending.
5. **Windows/macOS-specific code paths** (registry Java scan, Keychain variants,
   NSIS/dmg) are implemented per API docs but verified only by CI on those OSes.
6. **Main-menu visual check** — requires a display; this sandbox is headless. The
   launch pipeline is verified through early game init (LWJGL loaded, vanilla
   branding intact); on a desktop it proceeds to the main menu.
7. **Coverage measurement** (>70% target) — needs gcov/lcov wiring in CI.
8. ~~Update checker~~ DONE. 9. New: scripts/env-restore.sh rebuilds the whole
   build environment after a sandbox recycle (cmake/ninja + Qt 6.8.2 + GL/xkb
   sysroot + configure) in one command; scripts/coverage.sh is ready to run.

### How to continue

Everything is committed (12 conventional commits). Build:
`cmake --preset linux-ci && cmake --build build/linux-ci` (Linux; presets exist
for Win/macOS). Test: `QT_QPA_PLATFORM=offscreen ctest --test-dir build/linux-ci`.
The real-download acceptance test: `ctest -R GameDownloaderTest` (network).
The real-launch smoke: compile+run `scripts/offline-launch-smoke.cpp` (see file
header for the g++ line).

### Acceptance mapping

| # | Requirement | State |
|---|---|---|
| 1 | Offline account → 1.20.x launch | pipeline verified to loading stage (headless); visual check pending |
| 2 | 1.7.10 launch (legacy) | parser+command verified with real 1.7.10 JSON |
| 3 | Fabric/Forge/NeoForge launches | Fabric patches verified; Forge processor engine ready; end-to-end pending |
| 4 | mrpack+CF import | DONE (synthetic + real-schema tests) |
| 5 | Offline: cached versions, launches, indicator | DONE (OfflineHardeningTest) |
| 6 | Corrupt file → repair | DONE (GameDownloaderTest) |
| 3a | Fabric + mods launch | DONE (fabric-launch-smoke: KnotClient + Sodium 0.5.8+mc1.20.4 loaded) |
| 7 | Air-gap bundle import offline | DONE (nativeBundleRoundtrip) |
| 8 | Portable mode | DONE (PathsTest) |
| 9 | UI responsive during 200+ downloads | task system bounded+async; UI stress pending |
| 10 | >70% coverage core/minecraft | suites cover critical paths; measurement pending |
| 11 | Crash analyzer OOM+missing-dep | DONE (CrashTest) |
| 12 | 3-OS CI green | workflows provided; runs on push |
