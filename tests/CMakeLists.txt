# tests/CMakeLists.txt — unit tests (Qt Test), one target per module.
# Grows with the codebase: modules add their test files as milestones land.

set(OPENBLOCK_FIXTURES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

# Binary fixtures are stored next to their real files as <name>.b64 (the git
# mirror is text-only). Decode at configure time when the binary is absent —
# e.g. on a fresh CI checkout. No-op when binaries already exist locally.
# .gz.b64 variants are gzip-compressed first (large fixtures) — detected and
# inflated via the gzip magic bytes after base64 decoding.
foreach(_f nbt/reference.nbt nbt/reference.nbt.gz nbt/servers.dat
           packs/technic/mods/technic-mod.jar
           versionjson/manifest_v2.json
           versionjson/1.7.10.json versionjson/1.12.2.json
           versionjson/1.16.5.json versionjson/1.20.4.json
           versionjson/1.20.6.json)
    set(_bin "${OPENBLOCK_FIXTURES_DIR}/${_f}")
    if(NOT EXISTS "${_bin}")
        if(EXISTS "${_bin}.b64")
            set(_src "${_bin}.b64")
        elseif(EXISTS "${_bin}.gz.b64")
            set(_src "${_bin}.gz.b64")
        else()
            continue()
        endif()
        find_program(OPENBLOCK_PYTHON3 python3)
        if(NOT OPENBLOCK_PYTHON3)
            message(FATAL_ERROR "python3 needed to decode binary test fixtures")
        endif()
        execute_process(COMMAND "${OPENBLOCK_PYTHON3}" -c
            "import base64,sys;d=base64.b64decode(open(sys.argv[1],'rb').read())\nif d[:2]==b'\\x1f\\x8b':\n    import gzip;d=gzip.decompress(d)\nopen(sys.argv[0],'wb').write(d)"
            "${_bin}" "${_src}"
            RESULT_VARIABLE _rv)
        if(NOT _rv EQUAL 0)
            message(FATAL_ERROR "Failed to decode fixture ${_f}")
        endif()
    endif()
endforeach()

function(add_ob_test name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE openblock_core openblock_minecraft openblock_launch Qt6::Test)
    target_compile_definitions(${name} PRIVATE OPENBLOCK_FIXTURES_DIR="${OPENBLOCK_FIXTURES_DIR}")
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

# ---- core ----
add_ob_test(CryptoTest core/CryptoTest.cpp)
add_ob_test(FileSystemTest core/FileSystemTest.cpp)
add_ob_test(SettingsTest core/SettingsTest.cpp)
add_ob_test(TaskTest core/TaskTest.cpp)
add_ob_test(PathsTest core/PathsTest.cpp)

# ---- net ----
add_ob_test(NetTest net/NetTest.cpp)

# ---- minecraft ----
add_ob_test(RuleTest minecraft/RuleTest.cpp)
add_ob_test(MavenTest minecraft/MavenTest.cpp)
add_ob_test(VersionFileTest minecraft/VersionFileTest.cpp)
add_ob_test(ProfileTest minecraft/ProfileTest.cpp)
add_ob_test(ManifestTest minecraft/ManifestTest.cpp)
add_ob_test(AssetsTest minecraft/AssetsTest.cpp)
add_ob_test(InstanceListTest minecraft/InstanceListTest.cpp)
add_ob_test(GameDownloaderTest minecraft/GameDownloaderTest.cpp)  # real downloads

# ---- accounts / java / launch ----
add_ob_test(AccountsTest accounts/AccountsTest.cpp)
add_ob_test(JavaTest java/JavaTest.cpp)
add_ob_test(LaunchTest launch/LaunchTest.cpp)

# ---- modplatform ----
add_ob_test(LoaderTest modplatform/LoaderTest.cpp)
add_ob_test(ModPlatformTest modplatform/ModPlatformTest.cpp)
add_ob_test(SkinServerTest accounts/SkinServerTest.cpp)
add_ob_test(CrashTest crash/CrashTest.cpp)
add_ob_test(UpdateCheckerTest core/UpdateCheckerTest.cpp)
add_ob_test(OfflineHardeningTest launch/OfflineHardeningTest.cpp)
add_ob_test(ContentTest modplatform/ContentTest.cpp)

# ---- nbt ----
add_ob_test(NBTTest nbt/NBTTest.cpp)
