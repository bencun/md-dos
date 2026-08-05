# Runtime Assets

`MDFONT.DAT` is the generated, CP437-indexed bitmap family for the planned
640x480x16 Markdown Preview. It is checked in so normal Open Watcom builds do
not need FreeType or the host-side font generator.

Regenerate it with:

```sh
./tools/fontpack/build-fonts.sh
```

The source fonts, their license, provenance, and checksums are under
`third_party/go-fonts/`. The binary format is documented in
`tools/fontpack/README.md`.
