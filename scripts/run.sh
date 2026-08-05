#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
dosbox_app="$repo_root/dosbox-x/dosbox-x.app/Contents/MacOS/dosbox-x"
dosbox_conf="$repo_root/dosbox-x/run-286.conf"
mount_c="$repo_root/mount/c"
exe="$mount_c/build/MDDOS.EXE"

if [ ! -x "$dosbox_app" ]; then
    echo "DOSBox-X executable not found or not executable:"
    echo "  $dosbox_app"
    exit 1
fi

if [ ! -f "$exe" ]; then
    echo "Built executable not found:"
    echo "  $exe"
    echo "Run scripts/build.sh first."
    exit 1
fi

"$repo_root/scripts/sync-to-mount.sh"

exec "$dosbox_app" \
    -conf "$dosbox_conf" \
    -c "mount c \"$mount_c\"" \
    -c "c:" \
    -c "call run.bat"
