# Agent Instructions

## Build And Run

- Use `./scripts/build.sh` to build the project after code changes.
- Do not run `./scripts/run.sh`.
- Running the DOS app is a manual user step because it opens an interactive DOSBox-X session.
- If `./scripts/build.sh` fails because DOSBox-X cannot launch under sandboxing, rerun the same command with the required approval/escalation flow.

## Project Layout

- Canonical source lives in `src/`.
- `scripts/sync-to-mount.sh` copies source into `mount/c/src/mddos/`.
- `mount/c/src/`, `mount/c/build/`, `mount/c/WATCOM/`, and generated DOS files are local artifacts and ignored by git.
- `samples/TEST.MD` is the tracked sample file; the sync script copies it to `mount/c/TEST.MD`.

## Constraints

- Target MS-DOS 5.0+ and 286-class machines.
- Use Open Watcom for the DOS build.
- Keep the editor byte-oriented: ASCII/DOS OEM code page, no UTF-8 support.
- Prefer direct text video-memory updates over BIOS character output for editor rendering.

## Architecture doc
Keep architecture doc up to date as the project evolves.