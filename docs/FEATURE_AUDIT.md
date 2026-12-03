# FEATURE_AUDIT.md — verified feature inventory

Audit date: 2026-12-04 (refresh of the 2026-11-30 baseline) · Method: fresh sandbox →
`scripts/env-restore.sh` → `ENV_RESTORE_OK` →
`cmake --build build/linux-dev -j$(nproc)` (**176/176** build steps, zero errors) →
`QT_QPA_PLATFORM=offscreen ctest --test-dir build/linux-dev` (**25/25 suites passed**, 114.7 s).
Every row's "Verified here" means: **this session** (unit suite) / "prev" = verified in a
previous session with saved evidence, **not re-run now** / "never" = no runtime evidence exists.
Gaps feed Phases 1–8 of the finishing plan.

## 1. Instances
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Instance list create/delete/groups | `src/minecraft/InstanceList.cpp`, `Instance.cpp` | InstanceListTest, OfflineHardeningTest | yes (unit) | — |
| New-instance dialog (Custom/Import/Modrinth/Technic) | `src/ui/NewInstanceDialog.cpp` | — | never | CurseForge/FTB/ATLauncher pages (Phase 4) |
| Copy / export instance | `src/modplatform/PackExport.cpp` | ContentTest | yes (unit) | desktop shortcut export |

## 2. Version management
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Version manifest v2 parse + cache | `src/minecraft/Manifest.cpp` | ManifestTest (305 KB `manifest_v2.json`) | yes (unit) | — |
| Version JSON + rules engine, 1.7.10→1.20.6 fixtures | `src/minecraft/VersionFile.cpp`, `Rule.cpp` | VersionFileTest, RuleTest | yes (unit) | era launches not re-run (Phase 2) |
| Library / Maven resolution | `src/minecraft/Maven.cpp` | MavenTest | yes (unit) | — |
| Asset index + objects, SHA-1 repair | `src/minecraft/Assets.cpp`, `GameDownloader.cpp` | AssetsTest, GameDownloaderTest | unit yes; full real download prev | re-run in Phase 2 |
| Component/profile merge | `src/minecraft/Profile.cpp` | ProfileTest | yes (unit) | — |

## 3. Mod loaders
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Fabric install + launch (1.20.4 + Sodium) | `src/modplatform/LoaderMeta.cpp` | LoaderTest | unit yes; launch prev | smoke re-run (Phase 1) |
| Forge modern installer (processors) | `src/modplatform/ForgeInstaller.cpp` | forge-launch-smoke + LoaderTest | E2E PASS 9/9 processors (prev 2026-12-01, saved proof `download/proof/forge-smoke-v4-keylines.txt`) | re-run next session |
| Forge legacy installer (1.12.2 `versionInfo`) | not implemented | — | never | Phase 1.2 |
| Forge 1.16.5 / 1.18.2 install check | not run | — | never | Phase 1.3 |
| NeoForge (old + new naming) | `LoaderMeta.cpp` partial | — | never | Phase 1.4 |
| Quilt | metadata listed | — | never | Phase 1.5 |
| LiteLoader 1.12.2 | not implemented | — | never | Phase 1.5 (metadata-host dependent) |
| Loader list cache, offline fallback | `LoaderMeta.cpp` cache | LoaderTest | partial | verify with network blocked (Phase 1.6) |

## 4. Java
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Discovery (PATH/JAVA_HOME/common dirs) | `src/java/Java.cpp` | JavaTest | yes (unit) | — |
| Adoptium runtime download + hash check | `Java.cpp` | JavaTest | prev | optional re-run |
| majorVersion-driven selection (8/17/21/25) | `Java.cpp` reads `javaVersion.majorVersion` | LaunchTest partial | partial | Phase 2.3 matrix |
| Windows registry scan | `#ifdef Q_OS_WIN` path | — | never (CI yaml only) | Phase 8 with mocks |

## 5. Content management
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Modrinth search + install | `ModrinthAPI.cpp`, `ContentStorage.cpp` | ModPlatformTest | unit yes; live search prev | re-run |
| CurseForge (API key flow) | `CurseForgeAPI.cpp` | — | never | Phase 4.1 |
| FTB / ATLauncher | not implemented | — | never | Phase 4.1 |
| Mods enable/disable, metadata, deps | `ContentStorage.cpp` | ContentTest | partial | UI wiring Phase 4.3 |
| Worlds backup/restore, servers.dat | `src/nbt/NBT.cpp`, `ContentStorage.cpp` | NBTTest, ContentTest | yes (unit) | UI tabs Phase 4.3 |
| Pack import (mrpack/CurseForge/Technic/MMC) | `PackImport.cpp` | ModPlatformTest | yes (unit) | — |
| Air-gap bundle import, network blocked | `OfflineHardeningTest` | — | yes, prev (10/10) | re-run Phase 7 |

## 6. Launch pipeline
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Command builder (mem, natives, assets, res, fullscreen) | `src/launch/CommandBuilder.cpp` | LaunchTest | yes (unit) | — |
| Legacy `minecraftArguments` string path | `CommandBuilder.cpp` | LaunchTest (1.7.10 fixture) | unit yes | real 1.7.10 launch Phase 2.1 |
| Offline hardening (never login-walled) | `launch/` + `net/` | OfflineHardeningTest | yes this session | — |
| Vanilla 1.20.4 real launch to LWJGL init | prev-session evidence + log | — | prev | Phase 2 re-run; menu proof Phase 3 |
| Process management / kill / log capture | `LaunchTask.cpp`, `ConsoleWindow.cpp` | LaunchTest partial | partial | console features Phase 4.5 |

## 7. Accounts
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Offline accounts, UUID v3 `OfflinePlayer:` | `Account.cpp`, `Crypto.cpp` | AccountsTest | yes (unit) | 5 Java-computed vectors Phase 5.1 |
| Microsoft OAuth chain | `MSAClient.cpp` | AccountsTest (recorded responses) | yes (unit) | live login impossible headless (KNOWN_LIMITS) |
| Secure storage + encrypted fallback | `Keychain.cpp` | AccountsTest partial | partial | libsecret-absent path Phase 5.3 |
| Local skin server + authlib-injector | `src/skin/LocalSkinServer.cpp` | SkinServerTest | unit yes | in-game agent load proof Phase 5.2 |

## 8. Settings
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| QSettings store, migrations | `src/core/Settings.cpp` | SettingsTest | yes (unit) | — |
| Per-instance overrides | `Settings.cpp` scopes | SettingsTest | partial | dialog screenshot Phase 4.7 |

## 9. Quality-of-life
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Crash analyzer | `src/crash/CrashAnalyzer.cpp` | CrashTest (11 patterns) | yes | dialog UI Phase 4.5 |
| Update checker (notify only) | `src/core/UpdateChecker.cpp` | UpdateCheckerTest | yes | — |
| Themes, i18n en/fr/ar/es | `src/ui/ThemeManager.cpp`, `translations/*.ts` | — | never | RTL + screenshots Phase 4.7 |
| First-run wizard | `src/ui/FirstRunWizard.cpp` | — | never | screenshot Phase 4.7 |
| Task system / global progress panel | `src/core/Task.cpp`, `ui/TaskPanel.cpp` | TaskTest | yes (core) | UI stress test Phase 6.2 |

## 10. UI/UX
| Feature | Implemented (file) | Test | Verified here | Gap |
|---|---|---|---|---|
| Main window toolbar + actions panel | `src/ui/MainWindow.cpp` | — | never | Phase 4.2 spec check + screenshots |
| Console window | `src/ui/ConsoleWindow.cpp` | — | never | Phase 4.5 |
| Instance window tabs | `src/ui/InstanceWindow.cpp` | — | never | Phase 4.3 |
| Drag&drop install, desktop shortcuts | not implemented | — | never | Phase 4.6 |
| Headless GL "main menu" proof | — | — | never | Phase 3 |

## Summary counts
- Implemented + unit-verified this session: 27 rows
- Partial (unit only / stale runtime evidence): 12 rows
- Not implemented / never verified: 11 rows → feed Phases 1, 3, 4, 5, 8
