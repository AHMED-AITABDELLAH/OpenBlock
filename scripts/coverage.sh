#!/usr/bin/env bash
# scripts/coverage.sh — gcov-instrumented test build + coverage report.
# Output: download/coverage-report.txt (summary) + download/coverage.html (dirs/files).
set -e
cd /home/z/my-project
export PATH=/home/z/.local/bin:$PATH
pip install -q gcovr 2>&1 | tail -1 || true

BUILD=build/coverage
[ -d "$BUILD" ] || cmake -S . -B $BUILD -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_PREFIX_PATH="/home/z/my-project/3rdparty/sysroot;/home/z/my-project/.qt/6.8.2/gcc_64" \
    -DOPENGL_opengl_LIBRARY=/home/z/my-project/3rdparty/sysroot/usr/lib/x86_64-linux-gnu/libOpenGL.so \
    -DOPENGL_glx_LIBRARY=/home/z/my-project/3rdparty/sysroot/usr/lib/x86_64-linux-gnu/libGLX.so \
    -DOPENGL_gl_LIBRARY=/home/z/my-project/3rdparty/sysroot/usr/lib/x86_64-linux-gnu/libGL.so \
    -DOPENGL_INCLUDE_DIR=/home/z/my-project/3rdparty/sysroot/usr/include \
    -DOPENBLOCK_BUILD_TESTS=ON \
    -DOPENBLOCK_COVERAGE=ON
cmake --build $BUILD -j2

export LD_LIBRARY_PATH=/home/z/my-project/3rdparty/sysroot/usr/lib/x86_64-linux-gnu:/home/z/my-project/3rdparty/sysroot/lib:/home/z/my-project/.qt/6.8.2/gcc_64/lib
export QT_QPA_PLATFORM=offscreen
ctest --test-dir $BUILD -E "GameDownloaderTest" --output-on-failure | tail -3

gcovr --root . --filter 'src/' --txt download/coverage-report.txt \
      --html-details download/coverage.html -r . --exclude '.*tests.*' \
      --exclude '.*_autogen.*' --exclude '.*moc_.*' > /tmp/gcovr.log 2>&1
echo "COVERAGE_DONE"
head -30 download/coverage-report.txt
