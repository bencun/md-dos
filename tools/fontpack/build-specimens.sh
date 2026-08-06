#!/usr/bin/env sh
set -eu

repo_root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
font_dir="$repo_root/third_party/go-fonts"
host_build_dir="$repo_root/build/fontpack"
bakeoff_dir="$host_build_dir/bakeoff"
fontpack="$host_build_dir/fontpack"

# Compile the generator, verify the pinned inputs, and confirm that its default
# path can still regenerate the production pack before exercising test modes.
"$repo_root/tools/fontpack/build-fonts.sh"

mkdir -p "$bakeoff_dir"

generate_variant()
{
    name="$1"
    raster="$2"
    threshold="$3"
    body_size="$4"
    code_size="$5"
    h3_size="$6"
    h2_size="$7"
    h1_size="$8"
    coverage_levels="$9"
    variant_dir="$bakeoff_dir/$name"

    mkdir -p "$variant_dir"

    set -- "$fontpack" \
        --output "$variant_dir/MDFONT.DAT" \
        --bmp-specimen "$variant_dir/mono.bmp" \
        --raster "$raster" \
        --threshold "$threshold" \
        --pack-bpp 1

    if [ "$coverage_levels" -ge 4 ]; then
        set -- "$@" --gray4-specimen "$variant_dir/gray4.bmp"
    fi
    if [ "$coverage_levels" -ge 256 ]; then
        set -- "$@" --gray256-specimen "$variant_dir/gray256.bmp"
    fi

    set -- "$@" \
        --face "BODYR16,$body_size,$font_dir/Go-Regular.ttf" \
        --face "BODYB16,$body_size,$font_dir/Go-Bold.ttf" \
        --face "BODYI16,$body_size,$font_dir/Go-Italic.ttf" \
        --face "BODYX16,$body_size,$font_dir/Go-Bold-Italic.ttf" \
        --face "CODE15,$code_size,$font_dir/Go-Mono.ttf" \
        --face "H3B19,$h3_size,$font_dir/Go-Bold.ttf" \
        --face "H3X19,$h3_size,$font_dir/Go-Bold-Italic.ttf" \
        --face "H2B24,$h2_size,$font_dir/Go-Bold.ttf" \
        --face "H2X24,$h2_size,$font_dir/Go-Bold-Italic.ttf" \
        --face "H1B30,$h1_size,$font_dir/Go-Bold.ttf" \
        --face "H1X30,$h1_size,$font_dir/Go-Bold-Italic.ttf"

    "$@"

    if command -v python3 >/dev/null 2>&1; then
        python3 "$repo_root/tests/fontpack_test.py" \
            --allow-size-variants "$variant_dir/MDFONT.DAT"
    fi

    # BMP is the dependency-free exact output. On macOS, also provide PNG
    # copies that are easier to flip through in Preview and web-based tools.
    if command -v sips >/dev/null 2>&1; then
        for specimen in mono gray4 gray256; do
            if [ -f "$variant_dir/$specimen.bmp" ]; then
                sips -s format png "$variant_dir/$specimen.bmp" \
                    --out "$variant_dir/$specimen.png" >/dev/null
            fi
        done
    fi
}

generate_variant "01-current-native-mono-15" \
    "native-mono" 128 15 14 18 22 28 2
generate_variant "02-autohint-mono-15" \
    "auto-mono" 128 15 14 18 22 28 2
generate_variant "03-auto-light-threshold096-15" \
    "auto-light-threshold" 96 15 14 18 22 28 2
generate_variant "04-auto-light-threshold128-15" \
    "auto-light-threshold" 128 15 14 18 22 28 4
generate_variant "05-auto-light-threshold160-15" \
    "auto-light-threshold" 160 15 14 18 22 28 2
generate_variant "06-native-normal-threshold128-15" \
    "normal-threshold" 128 15 14 18 22 28 4
generate_variant "07-auto-light-threshold128-16" \
    "auto-light-threshold" 128 16 15 19 24 30 256
generate_variant "08-auto-light-threshold128-17" \
    "auto-light-threshold" 128 17 16 20 25 32 4

echo "Generated font bakeoff in:"
echo "  $bakeoff_dir"
echo "Each numbered directory contains a compatible MDFONT.DAT and mono.bmp."
echo "Selected grayscale variants also contain gray4.bmp; variant 07"
echo "contains gray256.bmp as the full-coverage quality ceiling."
