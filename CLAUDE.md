# CLAUDE.md - working on Dispatch

Dispatch is a mail, calendar, contacts and tasks program for AmigaOS 3.x (68040/68060 with FPU, MUI
3.8, AROS or MorphOS), written in C and laid out the way MailCraft is (github.com/UCS-Care-Group/mailcraft,
an Outlook-style program in Rust, MIT OR Apache-2.0): rail, folder pane, message list with reading
pane, ribbon, calendar/people/tasks. GPL-2.0-only (see `LICENSE`; `Licenses.txt` lists the work by
others it draws on). This file is for anyone, person or agent, picking the work up. Read it first,
then `README.md` and `docs/mailcraft-gap.md` (the plan of record).

## Layout

| Path | What |
|---|---|
| `core/` | Portable C99, no AmigaOS calls. |
| `host/` | Native-only code the tests use: POSIX sockets and OpenSSL behind `core/net.h`. Never built for the Amiga. |
| `amiga/` | The MUI front end: `main.c` (a stub for now), `lang.c`/`lang_table.h` (interface strings). |
| `lang/` | `strings.txt`: every interface string with German, French, Spanish and Italian (Outlook's terms); `ignore.txt`: literals that aren't words. |
| `tests/` | Native tests. |
| `tools/` | `test.sh` (native tests, what CI runs), `mklang.py`, `langcheck.py`, `gapcount.py`, `vbcc-aos68k-fpu`. |
| `docs/` | `mailcraft-gap.md`. |

## Build and test

    sh tools/test.sh            # TMP=<dir> to build somewhere other than /tmp

Amiga binary: `./build.sh` (`./build.sh fast` skips the tests). vbcc 0.9h in `/opt/amiga/vbcc`, NDK 3.2
in `/opt/amiga/ndk/Include_H`, MUI 3.8 headers in `/opt/amiga/mui/include` (or set `VBCC`, `NDK`, `MUI`).

## Rules of the project

- C99 that vbcc compiles; 68040 + FPU. The window fits 640x480; menus alongside the ribbon.
- Every interface string goes through `tr()` and has a row in `lang/strings.txt`.
- Don't use `rm -rf` in scripts or by hand on shared machines; move things aside.
- Commit identity: `Claude <noreply@anthropic.com>` or `Dispatch <dispatch@localhost>`. Never put a
  personal email address in commits, code or docs; test mail uses example.com/example.org/example.net.
