#!/usr/bin/env bash
# scripts/env-restore.sh — rebuild the disposable build environment after a
# sandbox recycle (tracked files persist; untracked dirs + system packages reset).
# Restores: cmake+ninja, Qt 6.8.2 (aqt), GL/xkb sysroot, cmake configure.
# Does NOT build — run `cmake --build build/linux-dev -j2` after.
set -e
cd /home/z/my-project

echo "[1/4] pip toolchain"
pip install -q cmake ninja aqtinstall 2>&1 | tail -1 || true
export PATH=/home/z/.local/bin:$PATH

echo "[2/4] Qt 6.8.2"
if [ ! -x .qt/6.8.2/gcc_64/bin/qmake ]; then
    # aqt's arch string varies by metadata version — resolve it dynamically.
    ARCH=$(aqt list-qt linux desktop --arch 6.8.2 2>/dev/null | head -1)
    aqt install-qt linux desktop 6.8.2 "$ARCH" --outputdir .qt > /tmp/aqt.log 2>&1
    [ "$ARCH" != "gcc_64" ] && ln -sfn ".qt/6.8.2/$ARCH" .qt/6.8.2/gcc_64
fi
ls .qt/6.8.2/gcc_64/bin/qmake

echo "[3/4] sysroot"
mkdir -p /tmp/sysroot-debs 3rdparty/sysroot
cd /tmp/sysroot-debs
apt-get download libglvnd-dev libgl1-mesa-dev libegl1-mesa-dev libglx-dev \
    libegl-dev libgles-dev libopengl-dev zlib1g-dev libxkbcommon-dev \
    libxkbcommon-x11-dev libvulkan-dev libgl-dev libglvnd0 libglx0 libopengl0 \
    libegl1 libgl1 > /tmp/apt.log 2>&1 || true
for d in *.deb; do dpkg -x "$d" /home/z/my-project/3rdparty/sysroot/; done
cd /home/z/my-project
SYS=/home/z/my-project/3rdparty/sysroot/usr/lib/x86_64-linux-gnu
for lib in libOpenGL.so.0 libGLX.so.0 libEGL.so.1 libGL.so.1; do
    [ -e "$SYS/$lib" ] || apt-get download "lib$(echo $lib | cut -d. -f1 | tr 'A-Z' 'a-z' | sed 's/^lib//;s/^opengl$/opengl0/')" > /dev/null 2>&1 || true
done
ls "$SYS/libGL.so" "$SYS/libEGL.so" "$SYS/libOpenGL.so"

echo "[4/4] configure"
export PATH=/home/z/.local/bin:$PATH
rm -rf build
cmake -S . -B build/linux-dev -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_PREFIX_PATH="/home/z/my-project/3rdparty/sysroot;/home/z/my-project/.qt/6.8.2/gcc_64" \
    -DOPENGL_opengl_LIBRARY=$SYS/libOpenGL.so \
    -DOPENGL_glx_LIBRARY=$SYS/libGLX.so \
    -DOPENGL_gl_LIBRARY=$SYS/libGL.so \
    -DOPENGL_INCLUDE_DIR=/home/z/my-project/3rdparty/sysroot/usr/include \
    -DOPENBLOCK_BUILD_TESTS=ON > /tmp/cfg.log 2>&1
echo "ENV_RESTORE_OK"
