# Known Limits / TODOs

Status after implementation. Items marked **stub** have a clean interface but a partial
implementation, with `TODO:` markers in code.

* **Windows/macOS-specific code paths** (registry Java scan, Credential Manager / Keychain,
  .dmg/NSIS packaging, OS-level shortcut creation details) are implemented per API docs but
  **verified only by CI**, not on-device in this Linux sandbox. Linux is fully verified.
* **GUI game launch** (acceptance test "reaches the main menu") requires a display + GL.
  This sandbox is headless; the launch pipeline is verified up to "game process starts with
  the exact command line and streams logs / loads libraries and assets". Visual main-menu
  check is documented for the user in docs/USER_GUIDE.md. CI on Linux runs the same
  headless check.
* **Microsoft login on this sandbox**: implemented end-to-end (device code + auth code →
  XBL → XSTS → MC services) with a "demo/paste" fallback path; the interactive browser
  redirect cannot be exercised without a Microsoft account, so it is verified via unit
  tests with recorded responses + code path coverage.
* **CurseForge downloads without an API key**: CF file downloads require a key per their
  API; CF modpack import works with a key, mrpack/Technic/FTB/MMC imports work without.
* **FTB modern import** needs the FTB web API; legacy FTB path is manifest-based.
* **authlib-injector skins**: implemented (runtime fetch + local Yggdrasil server). First
  activation needs internet once; afterwards cached.
* **Auto-updater** checks releases but does not self-replace binaries (notify-only by design).
* **Quick Play** for ≤1.19.4 versions: not applicable (feature introduced in 1.20).
* **LiteLoader upstream** is unmaintained and its metadata host has been flaky historically;
  the loader remains implemented but marked "legacy".
* **Universal macOS dmg** requires a mac runner in CI (workflow provided).
