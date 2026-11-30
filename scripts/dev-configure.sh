#!/usr/bin/env bash
# Local sandbox build configuration (Linux dev preset with aqt-Qt + local sysroot).
# CI does NOT use this script — it uses distro packages and the linux-ci preset.
set -e
cd /home/z/my-project
SYSROOT=/home/z/my-project/3rdparty/sysroot
QTDIR=/home/z/my-project/.qt/6.8.2/gcc_64
cmake -S . -B build/linux-dev -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_PREFIX_PATH="$SYSROOT;$QTDIR" \
    -DOPENGL_opengl_LIBRARY="$SYSROOT/lib/libOpenGL.so" \
    -DOPENGL_glx_LIBRARY="$SYSROOT/lib/libGLX.so" \
    -DOPENGL_gl_LIBRARY="$SYSROOT/lib/libGL.so" \
    -DOPENGL_INCLUDE_DIR="$SYSROOT/usr/include" \
    -DOPENBLOCK_BUILD_TESTS=ON "$@"
echo "Configured. Build with: cmake --build build/linux-dev"
echo "Run tests with: cmake --build build/linux-dev -t test  (or ctest --preset needs env)"
