# Contributing

1. Fork / branch (`feat/...`, `fix/...`), keep commits conventional
   (`feat(m9): ...`).
2. `clang-format` (config in repo) — format before committing.
3. Every feature lands with tests: `QT_QPA_PLATFORM=offscreen ctest`.
4. Layering rule: **no Qt Widgets in `src/core`, `src/minecraft`** (Qt
   Core/Network/Concurrent only) — keeps everything testable headless.
5. Long operations are Tasks (composable, cancellable) — never block the UI
   thread; never invent data: downloads go to Mojang endpoints, hashes verified.
6. Offline-first: every network path must degrade to cache or fail fast with an
   actionable message (see tests/launch/OfflineHardeningTest.cpp).
7. No telemetry. No Mojang asset redistribution. No auth bypass.
