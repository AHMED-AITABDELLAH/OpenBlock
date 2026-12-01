# COVERAGE.md — real coverage report

Measured 2026-11-30 via `scripts/coverage.sh` flow (gcovr + GCC coverage) on a
**full-suite run — including `GameDownloaderTest` (real Mojang downloads)**.
Coverage build: `-DOPENBLOCK_COVERAGE=ON` (`build/coverage`), tests offscreen.

```
QT_QPA_PLATFORM=offscreen ctest --test-dir build/coverage   → 100% tests passed, 25/25
gcovr --root . --filter 'src/' --txt download/coverage-report.txt ...
```

| Module | Lines covered | Total | Coverage |
|---|---|---|---|
| src/core/ | 1106 | 1438 | **76.9%** |
| src/minecraft/ | 779 | 935 | **83.3%** |
| src/nbt/ | 256 | 265 | 96.6% |
| src/skin/ | 104 | 124 | 83.9% |
| src/net/ | 285 | 404 | 70.5% |
| src/crash/ | 35 | 51 | 68.6% |
| src/modplatform/ | 710 | 1281 | 55.4% |
| src/java/ | 146 | 265 | 55.1% |
| src/launch/ | 232 | 448 | 51.8% |
| src/accounts/ | 181 | 445 | 40.7% |
| src/ui/ | 0 | 1639 | 0.0% (by design — see note) |
| **TOTAL src/** | 3834 | 7295 | **52.6%** |

Phase-6 gate: **core ≥ 70% ✓ (76.9%) · minecraft ≥ 70% ✓ (83.3%)**.

## Notes (honest reading of the numbers)
* Earlier runs (excluded `GameDownloaderTest`) understated minecraft/ at 63.2%;
  with the real-download test included it is 83.3%. The current table is the
  reference; re-run `scripts/coverage.sh` after changes.
* **src/ui/ is 0% by design**: test binaries link `openblock_core`,
  `openblock_minecraft`, `openblock_launch` only — the Widgets library is not
  exercised headless. UI verification = screenshots (Phase 4.7) + manual guide.
* Remaining below-target modules are network/platform-heavy:
  - `launch/` (51.8%): `LaunchTask` process paths need a real JVM game run
    (covered by smoke scripts, not unit tests) → Phase 2/3 acceptance runs.
  - `java/` (55.1%): Adoptium download paths + registry scans (platform).
  - `accounts/` (40.7%): MS OAuth live leg is unit-tested with recorded
    responses; keychain platform backends are OS-specific.
  - `modplatform/` (55.4%): Forge processor chain — partially covered;
    full E2E is Phase 1 (real installer runs).
* New in this run: `tests/minecraft/InstanceListTest.cpp` (dedicated CRUD/
  metadata/group/play-time persistence tests; audit previously flagged the
  module as indirectly-covered only). 25 test suites total, all passing.
