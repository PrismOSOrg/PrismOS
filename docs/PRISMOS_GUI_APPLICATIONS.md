# Building GUI applications in PrismIDE

PrismOS GUI Applications are PrismCC programs that open real desktop
windows. You author the layout in a source file and handle events in
PrismCC. No host compiler or separate toolkit is required.

## Create, run, and distribute a GUI app

1. Open **PrismIDE** and choose **New → PrismOS GUI Application** (`Ctrl+N`,
   then `4`). Enter a short project name, for example `BADGE`.
2. The starter contains `PRISMGUI.H` (the object-oriented library),
   `LAYOUT.H` (the badge view and handler), and `MAIN.C` (startup).
   Open a file in **Files** to change the controls, captions, or behavior.
3. Press **Ctrl+Enter** and save changes when prompted. Run opens a
   separate live window from the current source. In the Name Badge
   example, type a name and click **Make badge** (or press Enter in the
   field). Close the window or press **Ctrl+Esc** to stop the preview.
4. Press **Ctrl+B** to create `/DATA/BADGE/WINDOW.APP`. Run does not write
   or replace that file. Open `WINDOW.APP` in PrismOS File Manager to run
   the built version. To put it on the desktop, copy it into `/DESKTOP`
   under a unique 8.3 filename such as `BADGE.APP`.

Only the `.APP` file is needed to distribute the program. The destination
system must have the GUI Application runtime in its kernel. Existing
installations also need the updated IDE package to create and build the
new project type; see the [PrismIDE guide](PRISMIDE.md).

## Object-oriented library and direct API

New projects use [PrismGUI](PRISMGUI.md), a reusable class and interface
layer over the API below. The guide covers controls, event handlers, error
handling, and existing projects. The underlying functions remain available
for programs that prefer direct control.

## Define the UI with the direct API

For example, a window with a button and a label can use this `LAYOUT.H`:

```c
void build_ui() {
    gui_title("Example");
    gui_button(1, "Update");
    gui_label(2, "Ready");
}
```

Connect the control IDs in `MAIN.C`:

```c
#include "LAYOUT.H"

int main() {
    build_ui();
    while (1) {
        int id = gui_wait();
        if (id == 1) {
            gui_set_text(2, "Button activated.");
        }
    }
    return 0;
}
```

The runtime stacks controls top to bottom in creation order. IDs are
positive integers, unique within that window; they need not be sequential.
The desktop provides minimize and maximize/restore buttons. Minimizing does
not stop the app; the taskbar restores it. Maximizing widens the stacked
controls, but API v1 does not expose window sizes or custom layouts. Labels,
buttons, and single-line inputs are supported; there is no drag-and-drop
designer, grid, or custom drawing API.

## GUI API v1

| Call | Behavior |
| --- | --- |
| `int gui_title(string title)` | Set the title bar to 1–31 printable ASCII bytes. |
| `int gui_label(int id, string text)` | Add a noninteractive text label. |
| `int gui_button(int id, string text)` | Add a button. Clicking it or pressing Enter while focused activates its ID. |
| `int gui_input(int id, string initial)` | Add an editable field, optionally prefilled. Typing appends at the end; Backspace removes the last character. Enter activates the field's ID. |
| `int gui_set_text(int id, string text)` | Replace the text of an existing label, button, or field. |
| `string gui_text(int id)` | Return a VM string copy of a control's current text. An unknown ID is a runtime error, not an empty-string result. |
| `int gui_wait()` | Suspend until an activation is available, then return its ID. Waiting does not consume the execution budget. |

Buttons darken while pressed; releasing over the same button activates it.
Click or use Tab and Shift+Tab to focus a field or button. Control text is limited to
63 printable ASCII bytes. The window supports up to 10 controls and
queues at most 16 outstanding activations. The functions returning `int`
other than `gui_wait()` return `0` on success, `-2` for invalid arguments
(including duplicate or unknown IDs), or `-4` for capacity limits. Check
these results if constructing a layout dynamically.

Use `gui_wait()` rather than polling in a loop. Apps execute in short
slices, with an instruction budget of 200,000 between activations. A
`return` from `main` closes the window; PrismIDE reports the exit code.
The title-bar close button stops the app immediately, without invoking
an app callback. Each open window has its own controls, activation
queue, and VM state.

Classes can organize a GUI's controls and behavior:

```c
interface IValue<T> {
    T Current { get; }
}

class Value<T> : IValue<T> {
    private T value;
    public Value(T initial) { this.value = initial; }
    public T Current { get { return this.value; } }
}

class BadgeView {
    private IValue<string> caption;
    public BadgeView(IValue<string> caption) { this.caption = caption; }

    public void Build() {
        gui_button(1, "Update");
        gui_label(2, this.caption.Current);
    }

    public void Update() {
        gui_set_text(2, "Button activated.");
    }
}

int main() {
    IValue<string> caption = new Value<string>("Ready");
    BadgeView view = new BadgeView(caption);
    view.Build();
    while (1) {
        int id = gui_wait();
        if (id == 1) { view.Update(); }
    }
    return 0;
}
```

Objects and static members remain live across `gui_wait()` activations and
are isolated per window. See
[PrismCC interfaces](../PRISMCC_COMPILER_FEATURES.md#interfaces) and
[generic types](../PRISMCC_COMPILER_FEATURES.md#generic-classes-and-interfaces)
for the supported language subset and limits.

GUI apps can also use the [Application API](PRISMOS_APPLICATION_API.md)
for time, yielding, and scoped persistent data. Data is available only
when launching the built package. Console I/O (`print`, `read_text`,
`app_write`, etc.), raw files, shell commands, networking, raw graphics,
and hardware services are not available in GUI Applications.

PrismIDE uses `TARGET=GUI` and `API=1` in `PROJECT.PRJ`. GUI packages use
BCVM format 6 and a distinct desktop package flag. They use the normal
desktop window manager, but are not the same format as the built-in
native x86 GUI applications.
