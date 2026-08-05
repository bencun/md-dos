#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
src_dir="$repo_root/src"
sample_dir="$repo_root/samples"
dest_dir="$repo_root/mount/c/src/mddos"
build_dir="$repo_root/mount/c/build"
sample_dest="$repo_root/mount/c"

if [ ! -d "$src_dir" ]; then
    echo "Source directory not found:"
    echo "  $src_dir"
    exit 1
fi

if [ ! -f "$sample_dir/TEST.MD" ]; then
    echo "Sample Markdown file not found:"
    echo "  $sample_dir/TEST.MD"
    exit 1
fi

rm -rf "$dest_dir"
mkdir -p "$dest_dir" "$build_dir"
cp -R "$src_dir/." "$dest_dir/"
cp "$sample_dir/TEST.MD" "$dest_dir/TEST.MD"
cp "$sample_dir/TEST.MD" "$sample_dest/TEST.MD"

awk 'BEGIN {
  for (i = 0; i < 4096; ++i) {
    printf("%c", 65 + (i % 26))
  }
}' > "$sample_dest/BOUND4K.MD"

awk 'BEGIN {
  for (i = 0; i < 2048; ++i) {
    printf("128K test line %04d # heading-ish text with list - item and emphasis **x**.\n", i)
  }
}' > "$sample_dest/BIG128K.MD"

awk 'BEGIN {
  for (i = 0; i < 32768; ++i) {
    printf("2MB test line %05d # markdown **bold** `code` - item text text text text.\n", i)
  }
}' > "$sample_dest/BIG2M.MD"

awk 'BEGIN {
  printf("# Long line\n")
  for (i = 0; i < 4096; ++i) {
    printf("abcdefghijklmnopqrstuvwxyz0123456789")
  }
  printf("\n")
}' > "$sample_dest/LONGLINE.MD"

printf "No trailing newline markdown **bold** test" > "$sample_dest/NONEWLIN.MD"

echo "Copied source to:"
echo "  $dest_dir"
echo "Copied sample Markdown to:"
echo "  $dest_dir/TEST.MD"
echo "  $sample_dest/TEST.MD"
echo "Generated large-file test samples under:"
echo "  $sample_dest"
