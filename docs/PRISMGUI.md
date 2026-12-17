# PrismGUI: object-oriented GUI library

PrismGUI is a PrismCC library for the existing GUI Application API v1. It
provides control objects and an event-handler interface; it does not replace
the VM API or change the native desktop GUI SDK. Existing programs that call
`gui_*` directly continue to work.

## Get started

Create a **PrismOS GUI Application** in an updated PrismIDE. The project
contains `MAIN.C`, `LAYOUT.H`, and `PRISMGUI.H`. The library is copied into
each new project, so you can edit it without affecting other projects.
`LAYOUT.H` includes the library and contains the starter's `BadgeView`;
`MAIN.C` constructs it, checks the build result, and runs its event loop.
Build and run with Ctrl+B and Ctrl+Enter.

For an existing GUI project, copy `PRISMGUI.H` from a newly created GUI
project into the project folder, then add `#include "PRISMGUI.H"` to the
startup source or one of its included files. Include it only once: includes
are textual and PrismCC does not provide include guards. IDE builds restrict
includes to the project folder. The source maintained in this repository is
[PRISMGUI.H](../src/apps/prismcc_lib/PRISMGUI.H); new projects embed a copy
of that file. Updating PrismIDE does not overwrite existing project copies.

## Example

This complete `MAIN.C` adds a button and label. It handles construction
errors and returns a handler error instead of silently ignoring it.

```c
#include "PRISMGUI.H"

class UpdateHandler : IGuiEventHandler {
    private IGuiControl label;

    public UpdateHandler(IGuiControl label) {
        this.label = label;
    }

    public int OnActivate(int id) {
        if (id == 1) { return this.label.SetText("Updated"); }
        if (id == 3) { return 1; }
        return 0;
    }
}

int main() {
    GuiWindow window = new GuiWindow();
    IGuiControl label = new GuiLabel(2, "Ready");
    int result = window.SetTitle("Example");
    if (result != 0) { return result; }
    result = window.Add(new GuiButton(1, "Update"));
    if (result != 0) { return result; }
    result = window.Add(label);
    if (result != 0) { return result; }
    result = window.Add(new GuiButton(3, "Close"));
    if (result != 0) { return result; }
    result = window.Run(new UpdateHandler(label));
    if (result == 1) { return 0; }
    return result;
}
```

`GuiWindow.Add` accepts the `IGuiControl` interface, so a custom control
implementation can be substituted without changing the window. An event
handler implements only `IGuiEventHandler`; it need not inherit a window
class. The starter injects its input and label into `BadgeView` so that
event handling does not need to construct those controls.

## API

| Type or member | Behavior |
| --- | --- |
| `IGuiControl.Id` | Read-only integer ID supplied to the constructor. |
| `IGuiControl.Text` | Read-only current text from the runtime, including user edits. The control must already exist; an unknown ID faults the VM. |
| `IGuiControl.Create()` | Create the control and return the runtime status. Usually call `window.Add(control)` instead. |
| `IGuiControl.SetText(string text)` | Update existing control text and return the runtime status. A method, rather than a property setter, exposes failures. |
| `GuiLabel(int id, string text)` | Construct a label wrapper; `Add` creates it. |
| `GuiButton(int id, string text)` | Construct a button wrapper; `Add` creates it. |
| `GuiInput(int id, string initial)` | Construct a single-line input wrapper; `Add` creates it. |
| `GuiWindow.SetTitle(string title)` | Set the current window's title and return its status. |
| `GuiWindow.Add(IGuiControl control)` | Call `Create()` on a control; returns `-2` for `null`. |
| `GuiWindow.Run(IGuiEventHandler handler)` | Wait for activations and call `handler.OnActivate(id)` until it returns nonzero. Returns that value; returns `-2` for `null`. |
| `IGuiEventHandler.OnActivate(int id)` | Return `0` to keep waiting, or a nonzero result to leave `Run`. A handler may use `1` for normal close and negative values for errors, as in the example. |

`GuiControl` is an abstract base implementing the shared ID, text, and
`SetText` behavior. Extend it and override `Create()` to wrap another
compatible primitive, or implement `IGuiControl` directly. Its constructor
accepts the ID and initial text; subclasses can read `initial`. Check every
operation's return value. Runtime operations return `0` for success, `-2`
for invalid arguments or IDs, and `-4` for capacity/text limits. Custom
control and handler implementations can return their own nonzero results.

Constructors only create wrappers; `Add` creates the actual runtime control.
Do not use `Text` before a successful `Add`. A failed duplicate-ID `Add`
does not reserve a new control; using that wrapper's ID afterward can refer
to the existing control. An `Add` failure does not roll back earlier controls.
IDs must be positive and unique in the window. `SetText` reports an unknown
ID rather than faulting. Text is printable ASCII, at most 63 bytes; titles
must be 1–31 bytes. `Add` places controls vertically in call order.

There is one runtime window per GUI Application. `GuiWindow` is a facade for
that window, not a way to create additional windows. It does not own or retain
a collection of wrappers: keep references needed by handlers. `Run` waits
using `gui_wait`, and exiting it does not itself close the window; returning
from `main` does. The window close button stops the program immediately,
without calling the handler. Minimize keeps the program running and the
taskbar restores its window. Maximize widens the stacked controls; PrismGUI
does not provide resize callbacks or custom layout.

## Limits and compatibility

The current runtime supports 10 controls and 16 queued activations per
window. Labels, buttons, and single-line inputs are the only primitives;
there are no coordinates, removal, layout containers, delegates, or visual
designer in this library. GUI code runs in the restricted Application
environment. Objects and window state survive waits and are isolated per
window.

PrismGUI uses the in-OS compiler's class, interface, property, and virtual
dispatch subset, not the standalone host compiler. Library definitions
count toward PrismCC's limits, including 64 methods/constructors, 32 types,
and 32 KiB of source and includes. See the
[GUI Application guide](PRISMOS_GUI_APPLICATIONS.md) for runtime behavior and
the [PrismCC reference](../PRISMCC_COMPILER_FEATURES.md#classes) for language
semantics and current limits.
