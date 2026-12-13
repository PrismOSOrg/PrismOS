# PrismOS GUI IDE Coding-Agent Prompt

Copy the prompt below into your coding agent to ask it to build a small, native “Visual Studio-like” IDE for PrismOS.

---

You are a coding agent working in the existing PrismOS repository. Implement a useful, polished, native GUI IDE that runs inside PrismOS’s current desktop. The goal is a small, self-contained development environment inspired by Visual Studio—not a host-side application, mockup, or another console editor.

Do the implementation, integrate it into the OS build and desktop installation flow, update relevant documentation, and run the appropriate checks. Do not stop after producing a plan. If the full scope is too large for one safe change, first deliver a coherent working MVP that meets the “Required MVP” criteria, then complete the remaining “IDE features” in order of value. Keep the system bootable and preserve existing behavior at each step.

## 1. Inspect before changing code

Read the current built-in PrismIDE, existing GUI applications and SDK, desktop GUI protocol and service handlers, filesystem interface, PrismCC compiler and package formats, Makefile rules, app installer, and related documentation/tests. Identify which features already have usable APIs and which would require new OS services.

The repository already has a console-based PrismIDE and GUI user-mode applications. Keep the console IDE working. The new IDE must be a real desktop GUI application built using PrismOS’s current GUI application model.

Before adding interfaces or duplicating logic:

- Reuse existing file, compiler, event, drawing, app packaging, and installation mechanisms wherever possible.
- Keep any new kernel/desktop services small, explicitly validated, and limited to the operations the GUI IDE needs.
- Do not fake features, report success for failed operations, bypass user-mode isolation, or add an unrelated shell/terminal execution facility.

## 2. IDE layout and usability

Create a cohesive IDE window that works at the desktop’s current default size and remains usable when resized, if resizing is supported. Use a familiar layout:

- **Top menu/toolbar:** project and file actions, save, build, run/open output where supported, and the active build target.
- **Project/file explorer:** project name, folders and source files, selection, open-on-activation, refresh, and supported create/rename/delete actions.
- **Editor area:** one or more open document tabs, modified-state markers, and a clear active-tab state.
- **Bottom tool area:** switchable **Output** and **Problems** views, with a way to hide/show the panel if the GUI model permits.
- **Status bar:** active file, cursor line/column, insert/modified state, and current build target/result.

Use readable spacing, contrast, focus/selection states, and a restrained color theme consistent with the existing desktop. Make the UI keyboard-first; support mouse interactions only where the current GUI protocol can represent them reliably. Do not assume drag, hover, menus, or text input behavior exists without checking the implementation.

Handle narrow/small windows gracefully: prioritize the editor and status, avoid drawing outside the client area, and provide a simple way to access controls when the full layout does not fit. Use the existing resize event and window-size APIs if available.

## 3. Source editor

Provide a practical editor for PrismCC-supported source files:

- Character insertion, backspace/delete, Enter, arrows, Home/End, page navigation, and appropriate modifier-key behavior.
- Cursor tracking, selection, selection replacement, clipboard copy/paste where supported, and visible cursor/selection.
- Line numbers, scrolling, current line/column display, and clear handling of long lines.
- Indentation support, including useful Tab/Shift+Tab behavior where supported; avoid destructive or surprising auto-formatting.
- Bounded undo/redo history if it fits memory constraints. If full history is not safe, implement a small bounded history and clearly handle its limit.
- Find and find-next; provide replace if it can be implemented reliably within the UI/input model.
- Go to line, with validation and clear error feedback.
- Dirty/unsaved state per document. Prompt before closing a modified document, switching projects, or exiting; offer Save, Discard, and Cancel where feasible.
- Robust open/save behavior for empty files, newline-at-EOF, CRLF/LF, invalid or unsupported bytes, path limits, and files over the editor’s supported capacity. Never silently truncate a file and then overwrite the original.

### Syntax highlighting

Implement lightweight PrismCC-aware syntax highlighting for the language constructs the in-OS compiler actually supports. At minimum distinguish keywords, identifiers or known symbols, strings/chars, numbers, comments, and punctuation/operators using the rendering features already provided by the GUI. Keep colors readable in the active theme and make sure ordinary text remains legible.

Do not claim full C/C++ parsing or highlight unsupported syntax as if it were understood. Keep the lexer bounded and safe for malformed or very long input. Reuse an existing tokenizer/lexer if appropriate; otherwise add a small editor-side highlighter without changing compiler semantics.

### IntelliSense / code completion

Implement a modest, honest IntelliSense feature appropriate to PrismOS’s resources—not a full language server:

- Trigger suggestions on a suitable key (for example Ctrl+Space) and, only if reliable, after typing identifier characters.
- Suggest PrismCC-supported keywords, identifiers/functions/types visible in the current file, and symbols from other project files that can be read within configured limits.
- Allow keyboard navigation, acceptance, and dismissal. Insert only the selected completion and preserve surrounding text/cursor state.
- Show a short, useful detail (such as symbol kind or source filename) when available.
- Keep scanning bounded by file count, file size, and memory. Refresh suggestions after edits and project changes without freezing the UI.
- Label suggestions as lexical/index-based. Do not fabricate types, signatures, or semantic correctness. If the current compiler exposes no completion API, do not add a large language-server subsystem.

## 4. File explorer and documents

Provide a project-aware explorer and an open-file flow:

- Browse directories and files through the OS’s validated filesystem APIs.
- Open supported source files into editor tabs; clearly reject unsupported files or offer a safe read-only preview where practical.
- Create a source file and, where supported, a directory. Confirm destructive delete and avoid deleting files outside the selected project.
- Refresh the explorer after filesystem changes and show useful errors when a directory cannot be read.
- Support the OS’s real filename/path constraints. PrismOS’s FAT32 implementation uses 8.3 short names, so validate names before creating/renaming files and do not imply long filenames are supported.
- Keep project-root boundaries explicit. Normalize and validate paths; reject traversal or malformed paths rather than concatenating untrusted names.

## 5. Simple project files and project workflow

Implement a simple project concept that fits PrismOS and its storage limits:

- Create/open a project directory and show its files in the explorer.
- Use a small documented project manifest with an extension compatible with the filesystem (for example `.PRJ`). Keep the format deterministic, human-readable, bounded, and easy to validate; do not introduce a complex dependency or package manager.
- Store only useful project settings: project name, startup/source file, and build target (PrismCC app or `.PDR` driver). Add further settings only when the compiler/build pipeline genuinely supports them.
- Provide clear New Project, Open Project, and recent-project behavior only if it can be implemented safely and persistently. Do not create a “recent projects” feature that loses or corrupts state across restarts.
- A project build must use the manifest’s supported sources/settings. If PrismCC only supports compiling one source file and cannot link multiple files, make the project model accurately represent that limitation; do not claim multi-file linking.
- Missing, malformed, or unsupported project manifests must produce actionable errors. Preserve unknown manifest fields if the chosen format makes that practical, or reject them explicitly.

## 6. Build tools, output, and diagnostics

Use the real in-OS PrismCC compiler/backend, not a mock, host compiler, or simulated command output.

- Provide explicit build-target selection only for targets the compiler supports, including PrismCC application packages and `.PDR` driver packages if the backend supports them.
- Provide Build and, only when its semantics are clear, Rebuild. Show the actual output path and build result.
- Save or ask to save modified source before compiling. Do not compile stale on-disk contents while implying the edited buffer was built.
- Populate an **Output** pane with real build start/result information, compiler messages, and errors. Keep output bounded and scrollable; never overflow fixed buffers.
- Populate a **Problems** pane with structured diagnostics when available: severity, message, source path, line, and column. Selecting a diagnostic should open the file and move the cursor to its location.
- If the compiler currently returns only a plain error string, inspect and improve the compiler’s diagnostic interface as needed to provide accurate source locations. Preserve useful text and make any ABI/API changes consistently across call sites.
- Clearly distinguish compile errors, unsupported targets, filesystem errors, output-write errors, and successful builds. Never display success if compilation or package writing failed.
- Clean or replace only IDE-generated output known to belong to the project. Ask before overwriting an existing user file; do not perform broad cleanup.

## 7. Runtime, security, and resource constraints

PrismOS GUI apps run in isolated user mode. Follow the established GUI app ABI and use only validated OS services.

- Inspect the current GUI protocol for window events, keyboard input, drawing, file listing, segmented reads, writes, app launching, and compiler access. Do not assume a service exists just because a related operation exists.
- If the GUI app cannot safely save files or invoke compilation through existing services, add the smallest explicit GUI service(s) needed. Validate caller buffers, lengths, paths, output locations, target type, and service arguments at the OS boundary.
- Do not expose arbitrary kernel memory, raw disk access, unrestricted system calls, or general shell execution to the IDE.
- Respect GUI component/cell/bitmap limits, user address-space and heap limits, process limits, fixed-size protocol structures, and the desktop’s supported number of windows.
- Bound document sizes, project/file counts, output history, completion indexes, undo history, and diagnostic counts. Show a clear message when a limit is reached.
- Avoid unbounded stack allocations, excessive redraws, busy waiting, and UI stalls during directory scans, parsing, or compilation. Yield/poll using existing GUI patterns.
- Preserve existing app package compatibility, startup/boot behavior, and user data. Do not overwrite valid existing desktop apps or project files during installation.

## 8. Required MVP

The first working version must, at minimum:

1. Launch as a native GUI app from the PrismOS desktop.
2. Open and edit a source file; show line numbers, basic syntax coloring, cursor position, and unsaved state.
3. Save safely through a validated OS API, including correct handling of failed writes and size limits.
4. Browse project files and create/open a simple project with a documented manifest.
5. Build at least one real PrismCC target and display its real output and failure/success status.
6. Show compiler diagnostics and navigate to a source location when the compiler provides one; if it does not, improve the compiler interface enough to support this for errors it can locate.
7. Preserve existing PrismIDE and other GUI apps.

Then complete IntelliSense, richer project behavior, more editor commands, and both build targets where supported. If any requested feature is blocked by a genuine OS/compiler limitation, implement the closest safe, honest fallback, document the limitation, and do not fake the feature.

## 9. Integration, tests, and handoff

- Add the GUI app to the correct build/package targets and normal desktop installation flow. Ensure it has a useful desktop name/icon if the existing packaging path supports icons.
- Follow existing app lifecycle, memory allocation, event-polling, drawing, and error-reporting conventions.
- Update the relevant user and developer documentation: launch instructions, project format, keyboard shortcuts, supported source/build targets, limits, and known limitations.
- Add focused tests for logic that can be tested independently: manifest validation, path/name validation, source-size limits, completion/diagnostic parsing, and compiler/service error handling. Do not add tests that merely restate constants.
- Run the smallest relevant tests, GUI-related tests, and build targets; escalate to a broader build if integration changes warrant it.
- If QEMU/GUI runtime testing is available, boot PrismOS and exercise: launch, create/open project, edit, save, reopen, build success, build failure with navigation, IntelliSense, window resize, and unsaved-change prompts.
- Finish with a concise report listing implemented features, important limitations, files/areas changed, exact commands run, and whether each check passed. State clearly what was not runtime-tested.

---
