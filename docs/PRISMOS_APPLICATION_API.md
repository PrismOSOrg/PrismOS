# PrismOS Application API v1

The **PrismOS Application** project is for interactive text applications. It
uses the in-OS PrismCC compiler and BCVM, and builds a distributable
`PROGRAM.APP`. It does not build a native desktop window, a legacy PrismCC
APP, or a PDR driver. No host toolchain, SDK download, or include file is
needed for the public API calls.

For windowed applications, use the separate
[PrismOS GUI Application project](PRISMOS_GUI_APPLICATIONS.md).

## From source to a running application

1. Open **PRISMIDE.APP** on the desktop. Select **New** (`Ctrl+N`), then
   **PrismOS Application** (`2` or arrows and Enter). Enter a short project
   folder name, such as `HELLO`. The starter in `/DATA/HELLO/MAIN.C` asks
   for a name and greets you.
2. Edit the source. Type `app_` and press `Ctrl+Space` to see API names.
   **Run** (`Ctrl+Enter`) compiles the saved source in memory and starts
   it in the **Run** pane. Save when prompted. Type into the pane when it
   requests input. Use `Ctrl+Esc` to stop.
3. **Build** (`Ctrl+B`) writes `/DATA/HELLO/PROGRAM.APP`. Confirm if the
   output already exists. Compile errors appear in **Output** and
   **Problems**; press Enter in Problems to jump to a reported location.
   Run does not write or update the package.
4. To launch the built package, exit the editor, switch the desktop to
   the **Console**, and enter `/DATA/HELLO/PROGRAM.APP` at the PrismOS
   prompt. The console displays the program's exit code on normal exit.
5. Distribute the `.APP` file, not the compiler or IDE. Recipients can copy
   it to their PrismOS disk under an 8.3 name and launch its path from the
   console. The package is not installed as a native desktop icon. Reopen
   the source folder with **Open** or **Open last project** in PrismIDE.

Project files and textual includes use the same size and path limits as
other [PrismIDE projects](PRISMIDE.md). Exit code `0` conventionally means
success; choose a nonzero code to communicate an application error.

## API reference

Define `int main()` with no arguments. Execution begins at `main`; use
`return` to report a signed 32-bit exit code. Shell arguments are not
passed to this runtime. There are no install, background, or window
callbacks. For numeric results below, negative values denote errors unless
the input-specific behavior says otherwise.

| Call | Result and behavior |
| --- | --- |
| `int app_api_version()` | Returns `1`. Nonblocking. |
| `int app_write(string text)` | Writes up to 512 bytes without an automatic newline. Accepts printable ASCII and LF (`\n`). Returns the number of bytes written (zero is valid), `-2` for invalid text, or `-4` if the whole string cannot fit the per-call or remaining output budget. On error it writes nothing. Does not wait for input. |
| `string read_text()` / `string read_text(string prompt)` | Optionally shows a prompt, then waits for Enter. Returns 0–127 printable ASCII bytes; an empty line is an empty string, not EOF. Backspace edits the line. |
| `int read_key()` | Waits for a key. Returns a printable ASCII value, `10` for Enter or `8` for Backspace. The console returns `-1` for other unsupported keys; the IDE pane ignores unsupported keys and keeps waiting. |
| `int app_yield()` | Lets the OS do work, then returns `0`. In the IDE, the program resumes on a later desktop tick; at the console this gives resident drivers a scheduling opportunity. It is not a sleep and does not reset the execution budget. |
| `int app_elapsed_ms()` | Nonblocking elapsed milliseconds since launch, at the resolution of the system timer (10 ms). The result wraps modulo 2,147,483,648 ms. Waiting for input and yielding count toward elapsed time. |
| `int app_data_load()` | Reads the package's saved record and replaces the current load snapshot. Returns its byte count or a negative error; on failure the snapshot is empty. It can block briefly on disk I/O. |
| `string app_data_text()` | Returns a VM string copy of the latest load snapshot, or an empty string before a successful load. Check `app_data_load()` to distinguish an empty record from a failed load. Nonblocking; a save does not change the snapshot. |
| `int app_data_save(string text)` | Saves a 0–512 byte record of printable ASCII or LF. Returns the byte count on success or a negative error. Replaces a previously valid record using staged writes. Can block briefly on disk I/O. |

Press **Esc** at a console input prompt to cancel the Application; in the
IDE use **Ctrl+Esc**. Cancellation stops execution rather than returning a
string or a key. Input comes from the interactive console or pane, not a
stream, so these calls do not signal EOF.

Strings are length-delimited PrismCC values. Input and loaded strings use
the VM's bounded temporary string pool (64 slots and 4 KiB per launch).
Consume them before enough subsequent string results cause their slots or
storage to be reused. Calls reading a string argument do not retain it.

### Result codes

| Code | Meaning |
| --- | --- |
| `-1` | Persistent data unavailable in the IDE preview or for an unsupported package path. |
| `-2` | Invalid string value or disallowed byte. |
| `-3` | Saved data missing, unrecognized, or inaccessible; or the filesystem did not complete the write. |
| `-4` | Per-call size, output, or storage-call limit reached. |

PrismCC's ordinary `print`, `print_int`, and string helpers such as
`string_len` can also be used in an Application. If a `print` operation
runs over the shared output budget, execution stops; use `app_write` if
you need to check the remaining budget through its result. The VM limits
both normal and preview runs to 4 KiB of program output and an instruction
budget of 200,000. Preview input echoes count toward its capture budget.
Time spent waiting for input does not consume instructions.

### Persistent data and execution boundaries

There is one text record per package location. A package launched from
`/DATA/HELLO/PROGRAM.APP` stores its record in
`/DATA/HELLO/APPDATA/PROGRAM.DAT`. A save creates `APPDATA` if it does not
exist; a failed write may leave an empty directory. The record
has a format marker, and the API refuses to overwrite an unrecognized
existing file. Renaming or moving the package changes which record it
uses. Copy only the `.APP` to distribute it without sharing saved data.
This is scoped storage, not encryption or protection from the disk owner,
system tools, or unrestricted legacy programs.

The runtime derives the location from the path of the loaded package,
never from application input. There are no paths, handles, delete, or
directory APIs. Each launch may attempt at most 64 loads and saves combined.
The IDE preview does not touch persistent data; both load and save return
`-1` there. To try the [App Notes example](../examples/appnotes/MAIN.C),
copy its [project manifest](../examples/appnotes/PROJECT.PRJ) and source to
`/DATA/APPNOTES`, open `APPNOTES` in PrismIDE, and build it. Launch
`/DATA/APPNOTES/PROGRAM.APP`, enter a note, then launch it again to read
the previous note.

Application projects cannot use legacy raw file, shell, fullscreen,
pixel, driver, or physical-key services. Use `read_text` or `read_key`,
not the legacy `input_int` or `app_should_quit` built-ins. Native GUI
authoring, networking, and background tasks are not supported by this API.

## Versions and existing installations

PrismIDE records `TARGET=APPLICATION` and `API=1` in `PROJECT.PRJ`.
The compiler records API v1 in BCVM image format 5; the interpreter rejects
unsupported API versions before execution. A kernel that only understands
earlier BCVM images cannot launch these packages. Existing APP and PDR
projects still use their existing manifests and format 4 output; old
supported bytecode keeps its original behavior. The legacy `cc` command
does not build Application API projects.

Use an updated kernel and **PRISMIDE.APP**. The ISO supplies the updated
package on a fresh installation. On an existing installation, update the
desktop package as described in the [PrismIDE guide](PRISMIDE.md).
