#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
dosbox_app="$repo_root/dosbox-x/dosbox-x.app/Contents/MacOS/dosbox-x"
mount_c="$repo_root/mount/c"

if [ ! -x "$dosbox_app" ]; then
    echo "DOSBox-X executable not found or not executable:"
    echo "  $dosbox_app"
    exit 1
fi

"$repo_root/scripts/sync-to-mount.sh"

exec "$dosbox_app" \
    -c "mount c \"$mount_c\"" \
    -c "c:" \
    -c "call run.bat"
