# Decisions Log

Ambiguities resolved autonomously (no user available mid-task). Principle: choose the most
Prism-like behaviour. Newest last.

* **D1 Offline UUID** — UUID v3 (MD5) over the exact bytes of `OfflinePlayer:<name>` (no
  RFC-4122 namespace constant), matching Bukkit/Prism byte layout. MSB bits set per v3 spec.
* **D2 Offline auth args** — `--accessToken 0` + `--userType legacy` for pre-1.20 versions;
  1.20+ ignores userType; `--versionType release|snapshot|custom` derived from component
  metadata. Demo mode available via a separate launch menu entry (never default).
* **D3 Settings format** — JSON (not TOML) for machine+human editing simplicity; TOML kept
  out to avoid an extra dependency at runtime (tomlplusplus used only for tests/docs needs if
  ever added).
* **D4 Instance component file** — named `openblock-pack.json` (schema-compatible superset of
  MultiMC `mmc-pack.json`); we read both, write ours.
* **D5 Loader metadata sources** — Fabric/Quilt from `meta.fabricmc.net` / `meta.quiltmc.org`,
  Forge from `files.minecraftforge.net` maven + `maven.minecraftforge.net` promotions JSON,
  NeoForge from `maven.neoforged.net` (its own versions JSON), LiteLoader from
  `repo.liteloader.com` via Elastic xchannel JSON — all cached offline.
* **D6 CurseForge key** — requested on first CF use, stored in the credential store; CF
  browsing without a key shows setup instructions.
* **D7 FTB import** — modern FTB App packs are imported from their web API
  (`api.feed-the-beast.com`); legacy FTB monsters manifest via `instance.json` reader.
* **D8 Modpack exports** — "native bundle" zip = full instance incl. libraries/assets
  (air-gap transfer); Modrinth/CF exports contain only mod files per their formats' rules.
* **D9 Launcher updates** — check GitHub Releases of the configured repo (CMake
  `OPENBLOCK_UPDATES_REPO`), notify-only, never auto-install.
* **D10 Update channel** — `stable` default; `beta` shows pre-release notices.
* **D11 Console default** — show console on game start, keep open on exit (Prism default),
  configurable per instance & globally.
* **D12 Memory auto-size** — suggestion = min(8GiB, max(1.5GiB, totalRam/8)) for new
  instances; never auto-applied to existing ones.
* **D13 mclo.gs upload** — opt-in button in console; never automatic (privacy, telemetry=0).
* **D14 Quick Play** — 1.20+ uses `--quickPlayPath quickPlayPath.json` for multi-target join;
  single server join uses direct `--server --port` flags when supported (1.20.0+).
* **D15 Authlib-injector** — fetched at runtime from GitHub releases (latest known-good
  version pinned in `Config`), cached in `cache/`, hash-verified; disabled by default.
* **D16 Legacy assets** — pre-1.6 virtual assets built under `assets/virtual/legacy/`
  (index flag `virtual: true`), `mapToResources` variants under `assets/virtual/<id>/`.
* **D17 Icon themes** — built-in SVG set embedded as Qt resources; user theme dirs in
  `themes/` and `icons/` (QSS + SVG drop-in).
* **D18 Testing without display** — unit tests run with `QT_QPA_PLATFORM=offscreen`; CI runs
  the same suite on all three OSes.
* **D19 32-bit warnings** — detected via `sun.arch.data.model` from `JavaChecker`; warning
  dialog on launch when mismatched (32-bit JVM or 32-bit OS limits).
* **D20 Windows registry Java scan** — uses `QSettings` native registry
  (`HKEY_LOCAL_MACHINE\SOFTWARE\JavaSoft\Java Runtime Environment` + `JDK` keys).
