#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
src_dir="$repo_root/src"
sample_dir="$repo_root/samples"
asset_dir="$repo_root/assets"
go_font_dir="$repo_root/third_party/go-fonts"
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

if [ ! -f "$asset_dir/MDFONT.DAT" ]; then
    echo "Generated preview font pack not found:" >&2
    echo "  $asset_dir/MDFONT.DAT" >&2
    echo "Run ./tools/fontpack/build-fonts.sh first." >&2
    exit 1
fi

if [ ! -f "$go_font_dir/LICENSE.txt" ]; then
    echo "Go font license not found:" >&2
    echo "  $go_font_dir/LICENSE.txt" >&2
    exit 1
fi

rm -rf "$dest_dir"
mkdir -p "$dest_dir" "$build_dir"
cp -R "$src_dir/." "$dest_dir/"
cp "$sample_dir/TEST.MD" "$dest_dir/TEST.MD"
cp "$sample_dir/TEST.MD" "$sample_dest/TEST.MD"
cp "$asset_dir/MDFONT.DAT" "$sample_dest/MDFONT.DAT"
cp "$asset_dir/MDFONT.DAT" "$build_dir/MDFONT.DAT"
cp "$go_font_dir/LICENSE.txt" "$sample_dest/GOFONT.TXT"
cp "$go_font_dir/LICENSE.txt" "$build_dir/GOFONT.TXT"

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
echo "Copied preview font resources to:"
echo "  $sample_dest/MDFONT.DAT"
echo "  $sample_dest/GOFONT.TXT"
echo "  $build_dir/MDFONT.DAT"
echo "  $build_dir/GOFONT.TXT"
echo "Generated large-file test samples under:"
echo "  $sample_dest"
