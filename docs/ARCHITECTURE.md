# OpenBlock Launcher — Architecture

OpenBlock Launcher is an open-source (GPL-3.0) desktop launcher for Minecraft: Java Edition,
feature- and workflow-compatible with Prism Launcher, with first-class **offline** support:

1. **Offline accounts** — local profiles keyed only by a username, launched with the standard
   offline UUID (UUID v3 of `OfflinePlayer:<name>`).
2. **Offline operation** — after the initial downloads the launcher works with **no network**:
   stale caches are used when the network is unreachable, a global *Force offline mode* blocks
   all requests, and instances can be exported/imported as self-contained bundles.

The app never bundles or redistributes Mojang assets. All game files are downloaded at runtime
from Mojang's official endpoints (`piston-meta.mojang.com`, `libraries.minecraft.net`,
`resources.download.minecraft.net`). Offline accounts work only for singleplayer, LAN and
servers with `online-mode=false`; no server-side authentication is bypassed.

---

## 1. Layered architecture

Strict one-directional dependencies, top of the list depends on everything below it, never the
reverse. **`core/`, `minecraft/` may not include any Qt Widgets header** (Qt Core / Network /
Concurrent / Svg are allowed) so all logic is testable headless.

```
ui/         Qt Widgets: main window, dialogs, console, themes, translations
                │  (only ui/ includes <QMainWindow>, <QDialog>, …)
launch/     launch pipeline: preflight → update → process, console model, crash hooks
accounts/   offline + Microsoft accounts, keychain, skin manager, local skin server
modplatform/Modrinth v2, CurseForge, pack importers/exporters, mod metadata
java/       JVM discovery, compatibility, runtime auto-download
nbt/        minimal NBT reader/writer (worlds, servers.dat, level.dat summaries)
crash/      crash report / hs_err / log analyzer with suggestion database
updater/    GitHub releases update check (notify only)
minecraft/  domain model: version files, rules, components, assets, libraries, instances
net/        NetJob/NetRequest: caching (ETag), hash validation, retries, mirrors
core/       Paths, Settings, Logging, FileSystem, Task system, Crypto, i18n helpers
```

Target libraries (`src/`):

| Library       | Contents                                                                    |
| ------------- | --------------------------------------------------------------------------- |
| `openblock_core`        | core/ + net/ (Qt Core, Network, Concurrent)                     |
| `openblock_minecraft`   | minecraft/ + nbt/ (domain logic)                                |
| `openblock_launch`      | launch/ + java/ + accounts/ + modplatform/ + crash/ + updater/ + skin/ |
| `openblock_ui`          | ui/ (Qt Widgets, Svg)                                           |
| `openblock` (exe)       | `src/main.cpp`, CLI parsing                                     |

## 2. Key subsystems

### 2.1 PathService (`core/Paths`)
Single source of truth for every path. Decides root directory:
* **Portable mode**: a `portable.txt` next to the executable ⇒ root = exe directory.
* Otherwise: `%APPDATA%` (Windows), `$XDG_DATA_HOME` or `~/.local/share` (Linux),
  `~/Library/Application Support` (macOS). Overridable with `--dir`.

Derived paths: `instances/`, `accounts.json`, `settings.json`, `cache/` (with `meta/`
URL cache + `objects/` asset store), `runtimes/` (Java), `themes/`, `icons/`, `logs/`, `skins/`.
No other file may compute an app path.

### 2.2 Settings (`core/Settings`)
* JSON on disk, human-readable, `schemaVersion` field, ordered migration list
  (`0→1`, `1→2`, …) run before load; unknown keys preserved.
* Observer pattern (`SettingsEntry` with change signals), typed accessors.
* **Per-instance overrides**: `InstanceSettings` is a child store; unset keys fall through to
  the global store (suspender chain), so each instance can override Java, RAM, window size,
  args, env vars, pre/post commands, wrapper, console behavior.
* Atomic write: temp file + rename (`core/FileSystem::atomicWrite`).

### 2.3 Task system (`core/Task`)
* `Task` — abstract, composable, cancellable unit with `progress`, `status`, `finished` signals.
* `SequentialTask` / `ConcurrentTask` (thread-pool backed, configurable parallelism) compose
  tasks; every long operation in the app is a Task so the UI can show a global task panel and
  cancel anything.
* Task states: `Running/Failed/Succeeded/Aborted`; `setProgress(qint64 current, qint64 total)`.

### 2.4 NetJob layer (`net/`)
* `NetJob` (a Task) holds `NetRequest`s executed with bounded concurrency (default 10).
* `NetRequest` features: conditional GET (`ETag`/`If-None-Match`, `Last-Modified`), on-disk
  cache under `cache/meta/<url-hash>` with an index file, SHA-1/SHA-256/MD5 validation of the
  result, retry with exponential backoff + jitter (default 3 tries), **mirror fallback** list,
  per-request timeout, content-length progress, abort → UI never blocks (all I/O on workers).
* Download sinks: `FileSink` (atomic), `ByteArraySink`, `ValidationSink` wrapper.
* `Force offline mode` replaces the network access manager with one that fails fast; when the
  network is unreachable the cache layer serves stale entries (`stale-while-error`).

### 2.5 Minecraft domain (`minecraft/`)
* **Manifest** (`MojangVersionManifest`): fetch + cache `version_manifest_v2.json` (and the
  patch-notes-adjacent `experimental` list); typed structs for `release/snapshot/old_beta/
  old_alpha/experimental` with checksums; stale cache served when offline.
* **VersionFile**: full parse of Mojang's version JSON — `inheritsFrom`, `jar`, `mainClass`,
  `assetIndex`, `assets`, `arguments.game|jvm` (with conditional `rules`), legacy
  `minecraftArguments`, `libraries` (maven coords, `rules`, `natives`/`classifiers`,
  `downloads.artifact|classifiers|sources`), `javaVersion.majorVersion`, `logging` config,
  `releaseTime`, `type`. Defensive parsing: malformed JSON degrades to errors, never crashes.
* **Rules engine**: `Rule::applies()` for `os.name/arch`, `features` (e.g. `is_demo_user`,
  `has_custom_resolution`, `quick_play_*`), negation, ordered conjunction — exactly Mojang
  semantics.
* **Profile composition**: `MinecraftProfile` resolves the inheritance chain (Mojang base +
  component patches in order) producing: final libraries (deduped, last-wins), natives
  classifiers, JVM/game argument lists (append + replace rules), mainClass, asset index,
  java requirement, logging config. This is the same model Prism uses (patches = components).
* **Components**: `Component` = editable JSON patch (Minecraft, LWJGL override, Intermediary,
  Fabric Loader, Quilt Loader, Forge, NeoForge, LiteLoader, user patches). Each patch has
  uid, version, dependencies, `requires`/`conflicts`; stored per instance under
  `instance/mmc-pack.json`-compatible `openblock-pack.json`.
* **Assets**: `AssetIndex` parse; `assets/objects/<xx>/<hash>` hashed store (content-addressed,
  shared across instances); `virtual/legacy` mapping generated from index `map_to_resources`
  / `virtual` flags for pre-1.6 versions.
* **Natives**: extracted to `instance/natives/<timestamp>` from classifier jars with
  exclusions (META-INF/*), wiped before each launch.
* **Maven** (`MavenKoordinate`): parse `group:artifact:version[:classifier]`, compose
  `libraries/<path>` and download URLs on `libraries.minecraft.net` / mirror.

### 2.6 Accounts (`accounts/`)
* **Offline**: username only. Validation `^[A-Za-z0-9_]{3,16}$`. UUID = UUID **v3 (MD5)** of
  `OfflinePlayer:<name>` (RFC 4122 name-based, no namespace constant — byte layout identical
  to Bukkit/Prism). Multiple profiles, rename, delete, default account.
  Launch args: `--username <name> --uuid <offline-uuid> --accessToken 0 --userType legacy`
  (legacy versions use `--userType mojang` accepted too) + correct `--versionType`.
* **Microsoft (optional, never required)**: full flow — OAuth device-code (or auth-code)
  → Azure AD token → Xbox Live XBL → XSTS → Minecraft services → profile. Refresh token
  persisted; access token refreshed on demand. Credential material lives in the OS keychain
  (Windows Credential Manager / macOS Keychain / libsecret) with an **encrypted-file fallback**
  (ChaCha20-Poly1305, key = Argon2-style PBKDF2-HMAC-SHA256 over a machine secret; RFC 8439 /
  RFC 6070 test vectors in tests).
* **Offline skins**: optional authlib-injector (downloaded at runtime from its GitHub
  releases, never bundled) + a minimal built-in Yggdrasil-compatible local HTTP server
  (`accounts/LocalSkinServer`, QtNetwork only) serving user-chosen skin files per UUID,
  with an on/off toggle per account. Microsoft accounts fetch skins/cape from
  `sessionserver.mojang.com`.

### 2.7 Java (`java/`)
* Discovery: `PATH`, `JAVA_HOME`, common install dirs per OS, Windows registry
  (`HKLM\SOFTWARE\JavaSoft`), macOS bundles, Homebrew (`/opt/homebrew/opt/openjdk*`),
  SDKMAN (`~/.sdkman/candidates/java`), Flatpak/Snap runtime probing, Adoptium install dirs.
* `JavaChecker` runs `java -XshowSettings:properties -version` to parse version, vendor,
  64/32-bit, real path. Compatibility rules per MC version (8 → ≤1.16.5, 17 → 1.17–1.20.4,
  21 → 1.20.5+ …) with warnings and auto-size memory suggestion.
* Runtime manager: download matching Temurin JRE from Adoptium API v3 (`api.adoptium.net`,
  release=latest, image_type=jre) per major version (8/17/21/…) into `runtimes/jre-<major>/`,
  verify checksum, extract; manual override path per instance.

### 2.8 Launch pipeline (`launch/`)
`LaunchTask` (a Task) → steps:
1. **Preflight**: Java exists & compatible, disk space ≥ threshold, critical files present +
   hash re-check of client jar/libraries, natives dir wiped → *auto-repair* (re-download
   what failed) option.
2. **Update**: ensure assets/libraries/client jar via NetJob (skipped fully when offline and
   files exist).
3. **Launch**: build command line
   (`MinecraftLauncher::buildCommandLine`): wrapper → java → memory → JVM args (from
   profile rules: `-Djava.io.tmpdir`, `-Djna.tmpdir=`, `-XX:+UseG1GC`…, user overrides) →
   `-cp <ordered classpath>` → natives `-Djava.library.path` → logging
   `-Dlog4j.configurationFile=…` → mainClass → game args (rules-evaluated: demo flag,
   custom resolution, quick-play `--quickPlayPath` / direct `--world --server` for 1.20+) →
   auth args → `--width/--height/--fullscreen`.
4. **Process**: QProcess monitor → `ConsoleWindow` model with log-level colouring, filter,
   search, copy, clear, auto-scroll, mclo.gs upload (optional), kill; exit code + crash
   analyzer hook on abnormal exit.
* Play-time tracking, launcher minimize/close/reopen policies.
* CLI: `--launch <instance> [--profile <account>]`, `--import <file>`, `--offline`, `--dir`.

### 2.9 Mod platform (`modplatform/`)
* **Modrinth API v2** (`api.modrinth.com/v2`): search (facets), project, versions, version by
  hash (update check), dependency resolution (recursive, dedup), download with hash verify.
* **CurseForge API** (user-supplied key in Settings, stored locally): search, files,
  file-by-id download via CF CDN.
* **Mod model**: parse `fabric.mod.json` / `quilt.mod.json` / `META-INF/mods.toml` (Forge)
  / `mcmod.info` (legacy) — name, version, MC version range, dependencies, icon (extracted).
  Enable/disable = rename `.jar` ↔ `.jar.disabled`, delete, open folder.
* **Pack import**: `.mrpack` (`modrinth.index.json`: env support flags, files w/ hashes,
  downloads), CurseForge `manifest.json` (`projectID`/`fileID` resolution via API),
  MultiMC/Prism `mmc-pack.json` + `instance.cfg`, Technic `pack.json`, FTB (web API),
  ATLauncher zip. Import → instance folder creation → background download tasks.
* **Pack export**: Modrinth format, CurseForge manifest, native zip (full libraries+assets
  option for air-gap transfer).
* Worlds (NBT `level.dat`: name/last played/gamemode/version; backup zip/restore/copy),
  screenshots (thumbnails via QImage in ui only; core lists files), servers
  (`servers.dat` NBT read/write, ping via `ServerPing` TCP handshake), resource/shader packs
  (zip/folder listing with metadata), "Update all mods" with a preview diff.

### 2.10 Crash analyzer (`crash/`)
Regex + heuristics over crash reports (`crash-reports/*.txt`), `hs_err_pid*.log`, console log:
* `java.lang.OutOfMemoryError` (heap / metaspace / direct buffer) → increase RAM suggestion.
* Fabric `ModResolutionException` / missing dependency text → named mod suggestions.
* Known conflicts table (OptiFine+Fabric, duplicate mods, wrong Java version signatures,
  `UnsatisfiedLinkError` natives, GL context errors) → friendly dialog with actions
  (open logs, edit instance, raise memory).

### 2.11 UI (`ui/`)
* Main window: toolbar (Add Instance, Folders, Settings, Help, Accounts, Launch),
  instance grid/list with groups (drag & drop), search/sort, right-side actions panel
  (Launch/Kill/Edit/Change Group/Folder/Export/Copy/Delete/Create Shortcut), account
  selector, global task/progress panel, offline-mode status indicator.
* `InstanceWindow` tabs: Version (component editor), Mods, Resource Packs, Shader Packs,
  Worlds, Screenshots, Servers, Settings, Notes, Logs.
* `NewInstanceDialog` sidebar: Custom, Import, Modrinth, CurseForge, FTB, ATLauncher, Technic.
* Themes: light/dark/system + accent colour + icon themes + custom QSS import; high-contrast
  theme; i18n via Qt Linguist (en, fr, ar — RTL, es); first-run wizard; drag & drop import.
* Accessibility: keyboard shortcuts, scalable fonts, focus outlines.

## 3. Threading model
* UI thread never touches network or big files: every long op is a Task on the global
  task pool; dialogs connect to progress signals.
* Settings/instance JSON writes are atomic (tmp+rename); account store writes are
  serialized through a single mutex.
* `NetJob` uses one QNetworkAccessManager owned by the pool thread-safe layer; requests run
  via Qt event loop on the main thread but all parsing/heavy work is off-thread
  (Qt Network is async by design; file hashing runs on `QtConcurrent`).

## 4. Error handling & resilience
* Typed `Task::Failed(reason)` everywhere; UI shows actionable dialogs.
* All remote JSON parsed defensively (missing keys → defaults, wrong types → error).
* Cache-first + stale-on-error = the offline behaviour; the version list shows a
  "cached" badge when served from disk.
* Launcher logs rotate (`logs/openblock-{n}.log`, keep 5).

## 5. Risks (see also docs/DECISIONS.md)
1. **Forge/NeoForge installer processors** are the most fragile part (binary-jar parsing,
   processor steps). Mitigation: implement the processor runner per installer spec, test
   against real installer downloads; fall back to documented manual step.
2. **Java-only sandbox** (this dev environment is Linux): Windows/macOS code paths are
   implemented but verified by CI only.
3. **Headless CI cannot show the main menu**: acceptance test 1 is automated up to
   "JVM + game process reaches the loading stage and streams logs"; visual verification
   documented in the user guide.
4. **CurseForge API key**: user-supplied; import from CF packs without a key is limited.
5. Bundle size/8 GB disk: game data is downloaded into a scratch data dir for tests.
