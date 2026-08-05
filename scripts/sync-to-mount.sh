#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
src_dir="$repo_root/src"
dest_dir="$repo_root/mount/c/src/mddos"
build_dir="$repo_root/mount/c/build"

if [ ! -d "$src_dir" ]; then
    echo "Source directory not found:"
    echo "  $src_dir"
    exit 1
fi

rm -rf "$dest_dir"
mkdir -p "$dest_dir" "$build_dir"
cp -R "$src_dir/." "$dest_dir/"

echo "Copied source to:"
echo "  $dest_dir"
