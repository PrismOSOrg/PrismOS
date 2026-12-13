# PrismIDE desktop app

Click **PRISMIDE.APP** on the PrismOS desktop (or open `prismide` from Task
Manager). The boot ISO installs it once on new and existing disks without
overwriting an existing desktop file. To update or restore it, copy
`boot/apps/PRISMIDE.APP` from the ISO or `build/APPS/PRISMIDE.APP` to
`/DESKTOP/PRISMIDE.APP` while the disk is not in use. The original console
`ide` command is unchanged.

## Projects and builds

1. Select **New** and enter a short folder name. PrismIDE creates
   `/DATA/<folder>` with `MAIN.C` and `PROJECT.PRJ`. **Open** takes the name of
   an existing project folder in `/DATA`. **Open last project** remembers the
   most recently opened project across restarts in `/DATA/IDERECNT.DAT`.
2. In **Files**, select an entry and press Enter, or click it again to open
   it. Use **Menu** to create, rename and delete project entries or refresh
   the explorer. Rename stays in the same directory and requires affected
   tabs to be closed. Only empty directories can be deleted. The manifest
   and startup source are protected from rename and deletion.
3. Select **Build** to compile the startup source using the in-OS PrismCC
   compiler. Save unsaved buffers when prompted. The **Output** panel shows
   the result and path; **Problems** shows the first build failure and
   its location when available. Press Enter in Problems to jump to the
   location. Rebuild after editing if a location is marked stale.
4. Select **Run** (Ctrl+Enter) to compile the current APP project in memory
   and execute it. Save unsaved buffers when prompted. The **Run** pane
   shows program output and the exit code or runtime error. When the
   program asks for input, type in that pane. Press Enter to submit text
   or a number; a single-key prompt accepts the key immediately. Use
   **Stop** (Ctrl+Esc) to cancel execution, or **Menu > Show last run** to
   revisit its output.

The manifest is ASCII, up to 96 bytes, with the following fields in this order
(LF or CRLF, with an optional final newline). Unknown fields, versions and
targets are rejected.

```text
PRISMIDE 1
NAME=DEMO
SOURCE=MAIN.C
TARGET=APP
```

`NAME` is a display name; like a project folder name, it is 1-8 characters
from `A-Z`, `0-9`, `_` and `-`. Filenames use FAT32 8.3 names from the same
character set. `SOURCE` names one `.C` file at the project root. In Menu,
**Use selected root .C as startup** and **Switch APP / PDR target** update
the manifest. Builds use one translation unit, with textual includes inside
the project only, not multi-file linking. There are at most 32 input reads
(including repeated includes), about 32 KiB of source and includes, and a
bounded compiler nesting depth.

`APP` produces `BUILD.APP` (PrismCC bytecode, not a native GUI package);
`PDR` produces `BUILD.PDR` and requires `driver_init`, `driver_poll`,
`driver_shutdown`, and `main` entry points. See the
[PrismCC reference](../PRISMCC_COMPILER_FEATURES.md) for language and driver
details. **Build** asks before replacing either output. **Run** never reads
or overwrites `BUILD.APP`; it runs newly compiled bytecode. The Run pane
supports plain text, `read_text()`, `input_int()` and `read_key()`. Output is
limited to 4 KiB and execution to 200,000 bytecode instructions. Fullscreen
graphics, filesystem calls, shell commands, hardware and driver services
are not available in the text pane. To run a package that needs them, close
the IDE and launch it at the PrismOS console.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Ctrl+K | Command menu; arrows or first letter, then Enter |
| Ctrl+N / Ctrl+O | New / open project |
| Ctrl+Shift+O | Open the last project |
| Ctrl+E | Focus Files; press again to hide Files and return to the editor |
| Enter / Left / PgUp / PgDn in Files | Open entry / parent folder / previous or next page |
| Ctrl+Tab / Ctrl+W / Ctrl+Q | Next tab / close tab / exit IDE |
| Ctrl+S / Ctrl+B | Save active tab / build project |
| Ctrl+Enter / Ctrl+Esc | Run APP project / stop execution |
| Ctrl+L / Ctrl+D | Focus or toggle Output / Problems; arrow keys scroll |
| Ctrl+F / Ctrl+J / Ctrl+R / Ctrl+G | Find / find next / replace next match / go to line |
| Ctrl+Space | Lexical completion; arrows select, Enter accepts, Esc dismisses |
| Shift + navigation / Ctrl+A | Extend selection / select all |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / cut / paste within PrismIDE |
| Ctrl+Z / Ctrl+Y | One-step undo / redo for the active tab |
| Tab / Shift+Tab | Insert spaces to the next four-column stop / unindent current line |
| Esc | Cancel a prompt or return focus to the editor |

## Limits and interfaces

- Four open `.C`/`.H` tabs, up to 16 KiB per file including line endings.
  Empty files and files without a final newline are supported. Saves preserve
  LF or CRLF. Mixed line endings, non-ASCII bytes, and oversized files are
  rejected rather than truncated.
- Completion is lexical, not semantic. It uses supported keywords,
  identifiers from open tabs and up to eight other source files (4 KiB each)
  on the current explorer page. It does not infer types or match scopes.
- PrismIDE remembers one recent project. Close it before switching the
  desktop to the console. A modified tab prompts before close, exit or
  project switch.
- The GUI uses ordinary scene, cells and file-browsing services. IDE-specific
  services validate project paths and manifest/source data and constrain
  compilation to the manifest and fixed output names. Build work is deferred
  out of the user syscall and runs synchronously on the desktop loop; the
  desktop may pause briefly during compilation. The compiler emits one
  diagnostic, with source locations for lexical and expected-token errors.
- Saving stages a new FAT32 cluster chain before publishing it. Replacing a
  file temporarily needs room for both copies. This is not a journaled or
  power-loss-atomic filesystem.
