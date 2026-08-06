#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
tool_dir="$repo_root/tools/fontpack"
font_dir="$repo_root/third_party/go-fonts"
asset_dir="$repo_root/assets"
host_build_dir="$repo_root/build/fontpack"
host_cc="${CC:-cc}"

if ! command -v pkg-config >/dev/null 2>&1; then
    echo "pkg-config is required to locate the host FreeType library." >&2
    echo "On macOS with Homebrew: brew install freetype pkg-config" >&2
    exit 1
fi

if ! pkg-config --exists freetype2; then
    echo "FreeType development files were not found." >&2
    echo "On macOS with Homebrew: brew install freetype" >&2
    exit 1
fi

mkdir -p "$asset_dir" "$host_build_dir"

if command -v shasum >/dev/null 2>&1; then
    (
        cd "$font_dir"
        shasum -a 256 -c SHA256SUMS
    )
elif command -v sha256sum >/dev/null 2>&1; then
    (
        cd "$font_dir"
        sha256sum -c SHA256SUMS
    )
else
    echo "shasum or sha256sum is required to verify font sources." >&2
    exit 1
fi

freetype_cflags="$(pkg-config --cflags freetype2)"
freetype_libs="$(pkg-config --libs freetype2)"

# The cflags/libs variables intentionally undergo shell word splitting.
# shellcheck disable=SC2086
$host_cc -std=c99 -O2 -Wall -Wextra -pedantic $freetype_cflags \
    "$tool_dir/fontpack.c" $freetype_libs \
    -o "$host_build_dir/fontpack"

"$host_build_dir/fontpack" \
    --output "$asset_dir/MDFONT.DAT" \
    --specimen "$host_build_dir/font-specimen.pbm" \
    --bmp-specimen "$host_build_dir/font-specimen-mono.bmp" \
    --gray4-specimen "$host_build_dir/font-specimen-gray4.bmp" \
    --gray256-specimen "$host_build_dir/font-specimen-gray256.bmp" \
    --raster "auto-light-threshold" \
    --threshold 128 \
    --pack-bpp 2 \
    --face "BODYR16,16,$font_dir/Go-Regular.ttf" \
    --face "BODYB16,16,$font_dir/Go-Bold.ttf" \
    --face "BODYI16,16,$font_dir/Go-Italic.ttf" \
    --face "BODYX16,16,$font_dir/Go-Bold-Italic.ttf" \
    --face "CODE15,15,$font_dir/Go-Mono.ttf" \
    --face "H3B19,19,$font_dir/Go-Bold.ttf" \
    --face "H3X19,19,$font_dir/Go-Bold-Italic.ttf" \
    --face "H2B24,24,$font_dir/Go-Bold.ttf" \
    --face "H2X24,24,$font_dir/Go-Bold-Italic.ttf" \
    --face "H1B30,30,$font_dir/Go-Bold.ttf" \
    --face "H1X30,30,$font_dir/Go-Bold-Italic.ttf"

echo "Generated font pack:"
echo "  $asset_dir/MDFONT.DAT"
echo "Generated typography specimen:"
echo "  $host_build_dir/font-specimen.pbm"
echo "  $host_build_dir/font-specimen-mono.bmp"
echo "  $host_build_dir/font-specimen-gray4.bmp"
echo "  $host_build_dir/font-specimen-gray256.bmp"
