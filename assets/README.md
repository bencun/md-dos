# Runtime Assets

`MDFONT.DAT` is the generated, CP437-indexed bitmap family for the 640x480x16
Markdown Preview. The DOS loader reads it when F5 enters Preview and releases
its eleven independently allocated face blocks on return to the editor. It is
checked in so normal Open Watcom builds do not need FreeType or the host-side
font generator.

Regenerate it with:

```sh
./tools/fontpack/build-fonts.sh
```

The source fonts, their license, provenance, and checksums are under
`third_party/go-fonts/`. The binary format is documented in
`tools/fontpack/README.md`.
