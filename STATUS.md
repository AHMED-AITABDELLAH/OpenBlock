# OpenBlock Launcher — STATUS

Date: 2026-11-30 · GPL-3.0 · zero telemetry · offline-first
Repo state: **29 commits** on `main` (grows per phase — see `git log --oneline | wc -l`, this file no longer pins counts).
Truth sources: `docs/FEATURE_AUDIT.md` (per-feature evidence), `docs/KNOWN_LIMITS.md` (real limits only).

## Verified THIS session (2026-11-30, Linux sandbox, offscreen)
- `bash scripts/env-restore.sh` → `ENV_RESTORE_OK` (Qt 6.8.2 via aqt, GL sysroot, configure `build/linux-dev`).
- `cmake --build build/linux-dev -j$(nproc)` → **160/160 targets** linked, zero warnings shown in tail.
- `QT_QPA_PLATFORM=offscreen ctest --test-dir build/linux-dev --output-on-failure` →
  **100% tests passed, 24/24 suites** (Crypto, FileSystem, Settings, Task, Paths, Net, Rule, Maven,
  VersionFile, Profile, Manifest, Assets, GameDownloader, Accounts, Java, Launch, Loader, ModPlatform,
  SkinServer, Crash, UpdateChecker, OfflineHardening, Content, NBT), 116.6 s total.
  Note: tests require `LD_LIBRARY_PATH` pointed at `3rdparty/sysroot/usr/lib/x86_64-linux-gnu`
  in this sandbox (GL loader libs are not system-installed here).

## Previously verified (evidence saved, NOT re-run this session)
- Vanilla 1.20.4 real download (SHA-1 repair) + real launch reaching
  `Launched Version 1.20.4` and LWJGL init (stops only at headless GL).
- Fabric 1.20.4 + Sodium launch; Modrinth live search; Adoptium Java 17 runtime install;
  air-gap bundle import with networking blocked; MS OAuth chain against recorded responses.

## Honest unknowns (do NOT trust older claims)
- Forge: modern installer never completed E2E (stalled at 4/9 processors on 1.20.4-49.2.13);
  legacy 1.12.2 path, NeoForge, Quilt, LiteLoader: never runtime-verified → Phase 1.
- 1.7.10 and other era versions: parsed only, never launched → Phase 2.
- Main-menu screenshot: never obtained (headless) → Phase 3 attempts xvfb+llvmpipe.
- Windows/macOS code paths and NSIS/dmg: written, CI-only, unverified → Phase 8.
- Coverage numbers: never measured → Phase 6.

## Feature map
Per-feature file/test/gap table: `docs/FEATURE_AUDIT.md` (10 spec sections, 50 rows).

## Phase 1 progress (2026-12-01, this session)

Forge 1.20.4-49.2.13 processor chain — 4 root-cause fixes landed in
`src/modplatform/ForgeInstaller.cpp` + `src/minecraft/Maven.cpp`:

1. `MavenKoordinate` now parses `@ext` on the CLASSIFIER (`...:mappings@tsrg`
   -> `.tsrg`), so output artifacts resolve to `...-mappings.tsrg`, not
   `...-mappings@tsrg.jar` (validated by new MavenTest::classifierWithExtension).
2. Library downloads try the official installer's repo order: profile url ->
   libraries.minecraft.net -> maven.minecraftforge.net -> Maven Central ->
   installer-embedded `maven/` (all 20 profile + version.json runtime libs
   resolved through it in live runs).
3. Bracket artifact syntax `[g:a:v[:c][@ext]]` in processor ARGS and output
   keys now resolves to library-store paths (fixes ConsoleTool MCP_DATA
   "Input does not exist").
4. Processor output hashes: BOTH outputs key and value tokens now resolve
   through substituteData; processors whose outputs already verify are skipped.

Live evidence (`download/proof/forge-smoke-v4-*.log`): vanilla 1.20.4 download
SHA-verified; processor 4 (ConsoleTool MCP_DATA) output byte-exact vs the
profile's MAPPINGS_SHA (`a9852bd9...`, sha1sum verified on the produced file).
Full E2E verdict (all 9 processors + BootstrapLauncher launch) still pending
the next smoke run — the run was cut short by session end.

## Phase 1 VERDICT (2026-12-01, session 2): Forge 1.20.4 E2E — PASS

`forge-launch-smoke` completed the whole chain against the REAL
forge-1.20.4-49.2.13 installer (evidence: `download/proof/forge-smoke-v5-PASS.log`,
game output `forge-launch-game-output-PASS.log`):

1. Vanilla 1.20.4 download — SHA-verified, client jar 24,445,539 bytes.
2. **All 9/9 processors executed and verified** (BUNDLER_EXTRACT, MCP_DATA,
   DOWNLOAD_MOJMAPS, MERGE, BINARYPATCH client/server, FART, SRG → tsrg…).
3. Forge patch JSON produced (19,940 bytes); merged profile: mainClass
   `net.minecraftforge.bootstrap.ForgeBootstrap` (the real 49.2.13
   version.json pin), 125 libraries, **0 missing files**.
4. **Real launch**: process reached Forge's own bootstrap (EarlyDisplay
   panel, "Minecraft: Forge"), then stopped ONLY at headless GLFW init —
   the same boundary as the verified vanilla 1.20.4 launch. `FORGE SMOKE: PASS`.

Three real bugs found and fixed by this run (each would have shipped):

- `ForgeInstaller::downloadLibrary` ignored the profile's pinned `sha1`.
  libraries.minecraft.net serves HTTP 200 with a WRONG-BUILD mcp_config zip
  (`bf3becea...` vs pinned `55d51be7...`) — silent corruption. Now the pinned
  SHA1 is verified on every candidate download (Net::RequestSpec
  hashMode=Sha1) and a bad repo is rejected.
- Processor output-hash pins wrapped in literal quotes (`'a9852bd9...'`)
  never matched — verification now strips quote wrapping before comparing.
  (The produced mappings.tsrg was byte-perfect all along; the CHECK was broken.)
- The smoke wiped its whole data dir every run, making resume impossible in
  a recycled sandbox. New `OPENBLOCK_SMOKE_KEEP=1` mode keeps shared caches
  (assets/libraries/client jar) while still wiping instances+tmp, so every
  run re-verifies SHA-1s and re-extracts the installer.

Unit suite after these fixes: **24/24 passed** (offscreen, 93.6 s).
Still UNVERIFIED: game-window/mod-loading stage needs a desktop (headless GL
boundary); legacy 1.12.2, NeoForge, Quilt, LiteLoader chains → Phase 2.
