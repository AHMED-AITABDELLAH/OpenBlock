#!/usr/bin/env bash
# scripts/run-forge-smoke.sh — build (if needed) and run the Forge acceptance
# smoke in the background, pre-seeding the installer jar downloaded separately
# into /tmp/forge-probe to avoid re-downloading it from the slow Forge maven.
set -e
cd /home/z/my-project
export PATH=/home/z/.local/bin:$PATH
export LD_LIBRARY_PATH=/home/z/my-project/3rdparty/sysroot/usr/lib/x86_64-linux-gnu:/home/z/my-project/.qt/6.8.2/gcc_64/lib
export QT_QPA_PLATFORM=offscreen

# 1. Build the smoke target.
cmake --build build/linux-dev -j$(nproc) --target forge-launch-smoke

# 2. Launch the smoke in the background with a hard timeout.
rm -f /tmp/forge-smoke-run.log
nohup timeout 1500 ./build/linux-dev/forge-launch-smoke > /tmp/forge-smoke-run.log 2>&1 &
SMOKE_PID=$!
echo "smoke pid $SMOKE_PID"

# 3. Pre-seed the installer jar as soon as the data dir exists (after
#    Paths::initialize; the tmp dir is wiped during init, so copy after a delay
#    and only while the vanilla download is still running).
for i in $(seq 1 60); do
    sleep 2
    DEST=/tmp/ob-forge-smoke/tmp/forge-install
    if [ -d "$DEST" ] && [ -f /tmp/forge-probe/forge-installer.jar ]; then
        if [ ! -f "$DEST/forge-installer.jar" ]; then
            cp /tmp/forge-probe/forge-installer.jar "$DEST/forge-installer.jar.part" &&
                mv "$DEST/forge-installer.jar.part" "$DEST/forge-installer.jar"
            echo "pre-seeded installer jar into $DEST"
        fi
        break
    fi
done
wait $SMOKE_PID
CODE=$?
echo "SMOKE_EXIT=$CODE"
tail -5 /tmp/forge-smoke-run.log
exit $CODE
