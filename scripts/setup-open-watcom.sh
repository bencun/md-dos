#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
dosbox_app="$repo_root/dosbox-x/dosbox-x.app/Contents/MacOS/dosbox-x"
mount_c="$repo_root/mount/c"
setup_exe="$mount_c/ow/owsetup.exe"

if [ ! -x "$dosbox_app" ]; then
    echo "DOSBox-X executable not found or not executable:"
    echo "  $dosbox_app"
    echo
    echo "Put dosbox-x.app under:"
    echo "  $repo_root/dosbox-x/"
    exit 1
fi

if [ ! -f "$setup_exe" ]; then
    echo "Open Watcom setup executable not found:"
    echo "  $setup_exe"
    echo
    echo "Expected DOS path after mounting:"
    echo "  C:\\OW\\OWSETUP.EXE"
    exit 1
fi

exec "$dosbox_app" \
    -c "mount c \"$mount_c\"" \
    -c "c:" \
    -c "cd \\ow" \
    -c "owsetup.exe"
