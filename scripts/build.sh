#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
dosbox_app="$repo_root/dosbox-x/dosbox-x.app/Contents/MacOS/dosbox-x"
mount_c="$repo_root/mount/c"
build_dir="$mount_c/build"
build_log="$build_dir/BUILD.LOG"
dosbox_log="$build_dir/DOSBOX-X.LOG"
build_ok="$build_dir/BUILD.OK"
build_fail="$build_dir/BUILD.FAIL"

if [ ! -x "$dosbox_app" ]; then
    echo "DOSBox-X executable not found or not executable:"
    echo "  $dosbox_app"
    exit 1
fi

mkdir -p "$build_dir"
rm -f "$build_log" "$dosbox_log" "$build_ok" "$build_fail"

"$repo_root/scripts/sync-to-mount.sh"

if ! "$dosbox_app" \
    -silent \
    -fastlaunch \
    -c "mount c \"$mount_c\"" \
    -c "c:" \
    -c "call build.bat" \
    -c "exit" > "$dosbox_log" 2>&1
then
    echo "DOSBox-X failed while running the build."
    echo "Host log:"
    cat "$dosbox_log"
    exit 1
fi

if [ -f "$build_log" ]; then
    printf '\n%s\n' "----- DOSBox-X build output -----"
    cat "$build_log"
    printf '%s\n' "----- end build output -----"
else
    echo "Build log was not created:"
    echo "  $build_log"
    exit 1
fi

if [ -f "$build_ok" ]; then
    echo "Build succeeded: $build_dir/MDDOS.EXE"
    exit 0
fi

if [ -f "$build_fail" ]; then
    echo "Build failed."
    exit 1
fi

echo "Build status was not reported by DOS."
exit 1
