# PrismCC Compiler Features

This document describes the current feature set of the in-OS PrismCC compiler and BCVM runtime.

## Overview

- Compiler: `src/apps/prismcc_runtime.c`
- VM runtime: `src/apps/bytecode_vm.c`
- Bytecode format/opcodes: `src/apps/app_format.h`
- Shell integration command: `cc <input.c> <output.app>`
- Desktop integration: [PrismIDE](docs/PRISMIDE.md) builds APP, PDR, and
  [PrismOS Application](docs/PRISMOS_APPLICATION_API.md) projects with the
  same in-OS compiler. Application projects use a restricted runtime with
  an opt-in versioned API; not all legacy built-ins below apply to them.
  [GUI Application projects](docs/PRISMOS_GUI_APPLICATIONS.md) use the same
  compiler with desktop-specific layout and activation APIs. New GUI projects
  include the [PrismGUI object-oriented library](docs/PRISMGUI.md).

PrismCC compiles a C-like subset into BCVM bytecode packaged in the Prism app format.

## Language: Supported Types

- `int`
- `int8`, `int16`, `int32`
- `uint8`, `uint16`, `uint32`
- `char` (int-backed single-character value)
- `string`
- `float` (fixed-point with 3 decimal places)
- `void` (function return type)
- `int[N]` fixed-size arrays
- `struct` types with integer/string/float fields
- Class reference types and fixed-size arrays of class references

Notes:
- Integer aliases currently map to VM 32-bit integer behavior.
- Floats use fixed-point scaling (`1000`).
- String values are first-class VM values (descriptors).
- Local variable limit per function: 512.

## Language: Functions and Calls

- User-defined functions are supported.
- Function parameters support scalar and class reference types.
- Return values are supported.
- `void` methods are supported (`void name(...) { ... }`).
- Method overloading is supported by signature:
  - same name
  - different parameter type list
- Overload resolution is performed during compile/patch stage.

## Preprocessor and Includes

- Supports textual includes via:
  - `#include "relative/path.h"`
  - `#include <relative/or/absolute/path.h>`
- Include paths are resolved relative to the including file when not absolute.
- Header files (`.h`) are supported as normal include targets.
- Includes are expanded before lexing/parsing (single translation unit).
- Cyclic includes are rejected.

### Compiler diagnostic API

Kernel callers can use `prismcc_compile_file_diagnostic` for a source path and
1-based line and byte column on lexical and expected-token errors, including
errors in included files. A zero line and column and empty path mean no reliable
location is available, including for other compiler errors, preprocessing and
output failures, and source regions beyond the 256-span mapping limit. The
error string still describes the failure. The existing `prismcc_compile_file`
interface remains available.

## Language: Statements and Control Flow

- Variable declarations:
  - `int x;`
  - `int16 x;`
  - `uint32 x;`
  - `int x = 5;`
  - `float f = 1.250;`
  - `char c;`
  - `char c = 'A';`
  - `string s;`
  - `string s = "hi";`
  - `int a[8];`
  - `float samples[8];`
  - `string lines[8];`
  - `struct Person people[4];`
  - `struct Person p;`
- Assignment:
  - scalar assignment (`x = expr;`)
  - array element assignment (`a[i] = expr;`)
  - struct field assignment (`p.name = "neo";`, `p.age = 7;`)
- `if` / `else`
- `while`
- `for (init; condition; increment)`
- `return expr;` for non-void methods
- `return;` for void methods

## Language: Expressions and Operators

- Integer bitwise operators: `&`, `|`, `^`, `~`, `<<`, `>>`
- Hexadecimal integer literals: `0x...` / `0X...`
- Integer arithmetic:
  - `+`, `-`, `*`, `/`, `%`
  - unary `+`, unary `-`
  - `++a`, `--a`, `a++`, `a--` for `int` locals
- Float arithmetic:
  - `+`, `-`, `*`, `/`
  - `*` and `/` use fixed-point VM opcodes
  - `%` is not supported for float
  - mixing int and float in a single arithmetic operation is not supported implicitly
- Integer comparisons:
  - `==`, `!=`, `<`, `<=`, `>`, `>=`
- Function call expressions
- Parenthesized expressions
- String literals
- Char literals with single quotes (`'A'`, `'\n'`, `'\''`)
- Array element reads (`a[i]`)
- Struct field reads (`p.name`, `p.age`)

## Structs

- Type definition syntax:
  - `struct Person { int age; char initial; string name; };`
- Field types currently supported in structs:
  - `int`
  - `char`
  - `string`
- Struct variables are value containers backed by VM heap arrays.
- Struct initializers are not supported yet (declare first, then assign fields).

## Classes

The in-OS compiler and PrismIDE support a C#-inspired class subset. For a
complete example see [classes_prismcc.c](examples/classes_prismcc.c).

```c
class Counter {
    public int Value { get; private set; }
    public static int Created { get; private set; }
    public Counter(int initial) {
        this.Value = initial;
        Counter.Created = Counter.Created + 1;
    }
    public virtual int Next() {
        this.Value = this.Value + 1;
        return this.Value;
    }
}

int main() {
    Counter counter = new Counter(3);
    Counter same = counter;
    return same.Next();
}
```

- Classes are reference types. Assignments, arguments, returns and fields copy
  references, not objects. Uninitialized class variables and fields are
  `null`; compare references with `==` or `!=`. Dereferencing null faults the
  VM. Class locals can also be fixed-size arrays, e.g. `Counter items[4];`.
- Members are `private` by default, or explicitly `public`, `private`, or
  `protected`. Methods access fields and methods using `this`, or by name.
  An old data-only class with no modifiers, methods or base class retains
  public fields; `class Point p;` constructs its default instance for
  compatibility. In contrast, `Point p;` starts null.
- Constructors have the class name, can be overloaded, and may initialize a
  base constructor with `: base(arguments)`. When none is declared, a public
  parameterless constructor is supplied. The base parameterless constructor
  is called implicitly when no base initializer is given.
- A class has at most one base class, which must be defined first. Use
  `virtual`, `override`, and `abstract` methods for runtime dispatch; an
  abstract class cannot be instantiated, and concrete descendants must
  implement inherited abstract methods. An override has the same signature,
  return type, and accessibility as its base method. `base.Method()` calls the
  base implementation directly. Overloads select the most specific compatible
  class parameter; incomparable matches are errors. Numeric arguments must
  match the declared parameter type; integer-to-float conversion is not
  applied to calls.
- Properties have `get` and/or `set` accessors, either both automatic
  (`public int Value { get; private set; }`) or with explicit bodies
  (`get { return this.field; } set { this.field = value; }`). An accessor
  can have a more restrictive access modifier when both accessors exist.
  Properties can be `virtual`, `abstract`, or `override`; `base.Value` calls
  the base accessor directly. Interface properties are dispatched through
  their implementing accessors. Each automatic instance property uses one
  field slot. A getter-only automatic property has no writable accessor,
  even inside its constructor.
- `static` fields, methods, and properties belong to the type rather than an
  instance: use `Counter.Created`, or the member name inside the class.
  Static fields and automatic properties start at zero (null for class
  references) and each constructed generic type has separate storage. Static
  storage is shared by calls in one VM, preserved across GUI activations, and
  isolated between windows or separate runs. Static members cannot be virtual
  and require a type-qualified or unqualified access, not an instance.
  Isolated driver packages support static methods and explicit static
  properties, but **not static fields or automatic static properties**;
  their callback heaps are separate. The driver verifier rejects static-storage
  bytecodes.
- Objects, arrays and dynamic strings are managed per VM. A conservative
  tracing collector follows references through live stacks, frames, static
  storage, objects and arrays, including cycles. It may retain values that resemble live
  handles; allocation faults rather than overwriting live values when a heap
  limit is reached. GUI windows and isolated drivers have separate VM heaps.

This is not the full C# language: property or field initializers, expression-bodied
accessors, indexers, compound assignments/increments on properties,
static constructors/classes, destructors/finalizers, downcasts, reflection, namespaces, and `this(...)`
constructor chaining are not implemented. Class fields and
function/method signatures cannot contain arrays. Methods with the same
signature as an inherited method must explicitly override it; hiding is not
supported. Class sources must be compiled with the in-OS compiler, not the
standalone host compiler, and class packages require an updated PrismOS kernel.

## Interfaces

Interfaces define public method signatures and can inherit multiple
interfaces. A class can implement multiple interfaces after its optional base
class. Each concrete class must provide public methods with matching parameter
and return types; implementations may be inherited. Interface references can
hold implementing objects and dispatch calls to the actual implementation,
including virtual overrides.

```c
interface IView { int Draw(); }

class Button : IView {
    public int Draw() { return 1; }
}

int main() {
    IView view = new Button();
    return view.Draw();
}
```

Interface and base-class definitions must appear before the types that inherit
them. Default implementations, explicit implementations,
and casts or runtime type tests are not supported.

## Generic classes and interfaces

Classes and interfaces may declare up to four type parameters, including
multiple parameters and nested constructed types. Type arguments can be
integer aliases, `char`, `float`, `string`, classes, or interfaces. Different
constructed types are distinct and invariant.

```c
interface IValue<T> { T Get(); }

class Box<T> : IValue<T> {
    private T value;
    public Box(T initial) { this.value = initial; }
    public T Get() { return this.value; }
}

int main() {
    IValue<int> value = new Box<int>(42);
    return value.Get();
}
```

Optional `where T : Type`, `where T : class`, and `where T : new()`
constraints can be combined with commas and repeated for different
parameters. Type constraints require a compatible class or interface.
`class` accepts class/interface references or `string`; `new()` requires a
public parameterless constructor on a defined, non-abstract class, or an
integer or float type. A constrained class argument must be defined before
its constructor can be checked.

The compiler specializes each constructed type at compile time. Bodies and
constraints are checked when the type is used, not when an unused generic
definition is declared. This differs from C#'s generic type checking and
runtime representation. Generic methods, variance, `struct`/`notnull`/`unmanaged`
constraints, and the rest of C#'s generic features are not implemented.

## Built-ins: Console and Input

- `print(expr)`
  - overloaded behavior:
    - prints int when expression is int
    - prints string when expression is string
  - prints newline after output
- `print_int(expr)`
- `print_char(expr)`
  - prints one character from the low byte of int expression
  - does not print newline
- `print_color(colorExpr, stringExpr)`
- `read_text()`
- `read_text(promptStringExpr)`
- `input_int()`
- `read_key()` -> blocks for one key and returns its character, newline, backspace, or `-1` for an unsupported key; the integer result can be used directly in conditions
- Built-in key constants include `KEY_A` through `KEY_Z`, `KEY_0` through `KEY_9`, `KEY_ENTER`, `KEY_ESCAPE`, `KEY_BACKSPACE`, `KEY_TAB`, and `KEY_SPACE`.
- `read_key()` -> blocks for one key and returns its character, newline, backspace, or `-1` for an unsupported key
- `app_wait_key_release(key)` -> blocks until a physical key is released, yielding time to resident drivers while it waits; returns `0` if Escape was pressed instead
- `driver_service_call(driverId, operation, argument0, argument1)` -> synchronously calls a resident PrismCC driver's exported service and returns its integer result, or `-1` if unavailable/failed
- `driver_service_find(serviceType)` -> returns the first running resident driver that accepts service-discovery operation `0` with the given service type, or `-1` if none is available
- `print_input()`
- `input_len()`
- `input_eq("literal")`

## Built-ins: String

- `string_len(stringExpr)`
- `string_eq(stringExprA, stringExprB)`

## Built-ins: Filesystem

- `file_read(pathStringExpr)` -> returns string
- `file_write(pathStringExpr, textStringExpr);` -> status is produced and discarded in statement form
- `file_append(pathStringExpr, textStringExpr);` -> status is produced and discarded in statement form
- `file_exists(pathStringExpr)` -> returns int (`1` exists, `0` does not exist)

Path strings are passed directly to VFS operations in the VM.

Program data convention:
- Store app data files under `/DATA` (or `/DATA/APPS` for grouped app data).

## PrismCC Driver Modules

The in-OS compiler can build a driver package when the output filename ends in `.pdr` (`.pdrv` is also recognized on filesystems that support four-character extensions). The PrismOS FAT32 implementation uses 8.3 names, so `.pdr` is the supported on-disk suffix:

```text
mkdir /DRIVERS
cc /SERDRV.C /DRIVERS/SERIAL.PDR
driver start /DRIVERS/SERIAL.PDR
driver list
driver stop 1
```

Driver sources must define zero-argument `int driver_init()`, `void driver_poll()`, `void driver_shutdown()`, and `int main()` functions. `driver start` runs the three lifecycle callbacks as a resident service; `driver list` shows each active driver's ID, state, and package path (or reports when none are active); `driver stop <id>` requests shutdown. A resident driver that polls `driver_should_stop()` is also shut down when Esc is pressed; the check leaves non-Escape keyboard events queued for the shell or foreground app. `driver run` remains a synchronous foreground mode in which `main()` owns the lifecycle. The compiler validates the entry points and sets the driver package flag; driver packages cannot be launched as applications.

Any resident driver may additionally export `int driver_service(int operation, int argument0, int argument1)`. Apps call it with `driver_service_call(driverId, operation, argument0, argument1)`; the driver ID is the one shown by `driver list`. For discovery, a driver should return `1` for operation `0` when `argument0` matches one of its service-type identifiers, and `0` otherwise. Apps use `driver_service_find(serviceType)` to find the first matching running driver. The callback runs synchronously in that driver's isolated VM context and returns an integer to the app. A driver without this optional callback remains usable through its lifecycle but has no app-callable service. Legacy packages with 16-byte lifecycle tables remain loadable; recompile a package to include the optional service entry. Each callback is bounded to 256 VM slices, and a callback that exceeds that limit is stopped.

Driver hardware built-ins are compiled into BCVM operations and run by the ring-3 interpreter. Hardware access is available only through the kernel's validated system-call bridge:

- `driver_serial_write(string)` -> returns `0` on success, `-1` on invalid context/input.
- `driver_serial_read()` -> reads one queued COM1 byte, or `-1` if none is available.
- `driver_io_read8(port)` -> reads a byte from the allowlisted COM1 I/O range `0x3F8..0x3FF`; returns `-1` outside it.
- `driver_io_write8(port, value)` -> writes one byte in the COM1 range; returns `0` or `-1`.
- `driver_mmio_read32(address)` / `driver_mmio_write32(address, value)` -> access aligned 32-bit addresses only inside MMIO ranges registered by trusted kernel code through `driver_mmio_register_region()`.
- `driver_pci_find(vendorId, deviceId)` -> finds the first matching PCI function and returns its BDF encoded as `(bus << 16) | (device << 8) | function`, or `-1`.
- `driver_pci_read_config32(bdf, offset)` -> reads an aligned 32-bit PCI configuration register in the conventional 256-byte configuration space; returns `-1` for invalid or missing devices/offsets.
- `driver_pci_read_bar32(bdf, index)` -> returns a BAR's 32-bit base address, or `-1` if unavailable or above the 32-bit address space.
- `driver_pci_claim(bdf)` -> exclusively claims one PCI function for the current driver instance; returns `0` or `-1`.
- `driver_pci_enable(bdf, flags)` / `driver_pci_disable(bdf, flags)` -> enable or disable PCI I/O, memory decode, and bus mastering. Flags are `1`, `2`, and `4` respectively and may be combined with bitwise OR. The BDF must be claimed by this driver.
- `driver_pci_claim_io_bar(bdf, barIndex)` -> claims and sizes an I/O BAR on the claimed function, returning an opaque region handle or `-1`. I/O decode must be enabled and bus mastering must be disabled during BAR sizing.
- `driver_pci_io_read(handle, offset, width)` / `driver_pci_io_write(handle, offset, width, value)` -> perform aligned 8-, 16-, or 32-bit port access inside the claimed BAR's probed range.
- `driver_pci_claim_mmio_bar(bdf, barIndex)` -> claims and maps a 32-bit memory BAR up to 8 MiB, returning an opaque region handle or `-1`. Memory decode must be enabled and bus mastering must be disabled during BAR sizing. Mappings are uncached and are removed when the driver exits.
- `driver_pci_mmio_read32(handle, offset)` / `driver_pci_mmio_write32(handle, offset, value)` -> perform aligned 32-bit MMIO within a claimed, mapped BAR.
- `driver_pci_subscribe_irq(bdf)` -> subscribe to the claimed PCI function's legacy PIC interrupt line and return its IRQ number, or `-1` if the function has no usable line.
- `driver_irq_read()` -> dequeue one pending IRQ number, or `-1` if no event is queued.
- `driver_irq_dropped()` -> report IRQ notifications coalesced while waiting for acknowledgement or dropped because the bounded queue filled.
- `driver_irq_ack()` -> re-enable the subscribed PIC line after the driver has serviced the device interrupt and drained its queued events.
- `driver_dma_alloc(size)` -> allocates a zeroed, contiguous DMA buffer of at most 64 KiB below 4 GiB, returning an opaque handle or `-1`. Physical addresses are available through `driver_dma_phys(handle)` as a 32-bit bit pattern in an `int` (values at or above 2 GiB appear negative); compare the failure sentinel using `== -1`.
- `driver_dma_alloc_below(size, maxAddressExclusive)` -> allocates below a device-specific 32-bit DMA address limit.
- `driver_dma_read(handle, offset, width)` / `driver_dma_write(handle, offset, width, value)` -> access aligned 8-, 16-, or 32-bit values within an allocated DMA buffer.
- `driver_dma_free(handle)` -> frees a DMA buffer only while PCI bus mastering is disabled.
- `driver_should_stop()` -> nonblocking check for the Esc stop request; it does not consume other keyboard input.
- `driver_state_read(slot)` / `driver_state_write(slot, value)` -> read or update one of 32 persistent per-driver integer slots, useful across resident callbacks.

Each driver instance may claim one PCI device and at most eight BAR I/O regions, eight BAR MMIO regions, and eight DMA buffers. BAR I/O and MMIO handles are bounds-checked; I/O regions cannot overlap COM1. DMA buffers map into a dedicated virtual window and may reside below the requested physical address limit. The runtime disables bus mastering before reclaiming DMA memory, removes dynamic MMIO mappings, restores PCI command bits, and releases the device after normal exit or a contained user-mode fault. Drivers execute with user page permissions and cannot directly access supervisor memory or issue port I/O instructions; only the documented syscall services are available. BCVM packages containing app-only input, filesystem, or UI opcodes are rejected by the driver loader.

The AC'97 sample in `examples/ac97_prismcc.c` advertises audio service type `0x41554449` (`AUDI`), exports operation `1` to start a continuous tone using `argument0` as frequency in hertz, and operation `2` to stop playback. It requires an AC'97 codec with variable-rate audio support. A precomputed sine wave is repeated through a long DMA descriptor chain, and the resident driver restarts the chain if it reaches its end. `examples/piano_prismcc.c` discovers the audio service automatically and holds each tone until its physical key is released.

For a one-command QEMU setup, run `make run-piano`. It rebuilds the ISO, recreates the dedicated `build/piano-disk.img` without touching the normal disk image, copies both sources onto it, and automatically compiles and launches the piano with the AC'97 device attached. The audio backend defaults to silent; set `QEMU_AUDIO_BACKEND=alsa` or `QEMU_AUDIO_BACKEND=pa` if that host backend is available.

To use the piano on an existing PrismOS volume, copy the two sources as `/AC97.C` and `/PIANO.C`, then compile and run them from the OS shell:

```text
cc /AC97.C /DRIVERS/AC97.PDR
driver start /DRIVERS/AC97.PDR
driver list
cc /PIANO.C /APPS/PIANO.APP
/APPS/PIANO.APP
```

The piano automatically discovers the running audio driver. Play with `Z X C V B N M ,` (white keys) and `S D G H J` (black keys), and press Escape to exit. Stop the driver afterward with `driver stop <id>`.

Resident drivers are scheduled round-robin from the 100 Hz PIT tick, one driver slice per tick. A timer interrupt requests a yield, which the isolated BCVM checks at most every 128 bytecode instructions; slices also have a 5,000-instruction ceiling. This is preemptive time-slicing at BCVM instruction boundaries on a single CPU, not parallel execution. The foreground `driver run` command remains synchronous.

Interrupt delivery is limited to claimed PCI devices using an eligible legacy 8259 PIC IRQ line. IRQ0 (timer), IRQ1 (keyboard), IRQ2 (cascade), IRQ4 (COM1), IRQ8 (RTC), and lines already owned by kernel handlers cannot be claimed. The IRQ handler only queues an event; it never runs driver code. After subscribing with `driver_pci_subscribe_irq(bdf)`, the driver reads events in `driver_poll()` with `driver_irq_read()`, acknowledges the device through its BAR, drains the queue, then calls `driver_irq_ack()` to re-enable the PIC line. The line remains masked until acknowledged to prevent an unserviced device from causing an interrupt storm. MSI/MSI-X and APIC interrupt routing are not supported.

Existing packages should be recompiled with the in-OS compiler to include resident lifecycle metadata and the new interrupt built-ins.

The COM1 example at `examples/serdrv.c` polls the UART line-status/data registers and echoes received bytes. It temporarily disables UART receive IRQs to avoid competing with the kernel's UART IRQ handler and restores them in `driver_shutdown()`. Place a copy at `/SERDRV.C` on the PrismOS volume before compiling.

The standalone host tool `make prismcc` remains the minimal one-function app compiler. `.pdr`/`.pdrv` modules and driver host calls are supported by the in-OS compiler command `cc`.

## Arrays

- Fixed-size declaration with constant positive size (`int a[16];`, `float a[16];`, `string a[16];`, `struct T a[16];`, `Counter a[16];`)
- Zero-initialized when created
- Indexed read/write:
  - `x = a[i];`
  - `a[i] = x;`

Runtime behavior:
- Array storage is VM heap backed (handle-based)
- Out-of-range access fails VM execution

## Compiler and Runtime Limits

Compiler-side limits:
- Source size: 32 KiB
- Code size: 48 KiB
- Data size: 16 KiB
- Max locals: 512
- Max functions: 64
- Max call patch sites: 256
- Max classes, interfaces, and constructed generic types combined: 32;
  max generic definitions: 16; max type parameters per definition: 4;
  max nested type parsing/specialization depth: 12
- Max class and interface methods/constructors combined: 64 (each property
  accessor counts as a method); max properties: 64; max instance fields per
  class: 16 including inherited and automatic-property backing fields; max
  parameters per method: 16
- Max static fields and automatic-property backing fields combined: 128 per VM
- Max class method call sites: 256

VM-side limits:
- Stack entries: 256
- Call depth: 32
- Max VM steps per run: 200000
- Input buffer: 127 chars
- Heap string slots: 64 (data pool 4096 bytes)
- Heap array slots: 64 (cell pool 1024 int cells)
- Heap object slots: 128 (up to 16 fields each)

## Shell Workflow

1. Write source file (for example under `/examples`).
  - You can split reusable code into headers and include them.
2. Compile in PrismOS shell:
   - `cc /path/program.c /path/program.app`
3. Run app:
   - `/path/program.app`

### Small Standard Library (Headers)

The repository now includes a small header-only standard library under `/examples/std`:

- `/examples/std/prism_string.h`
  - `std_str_len`, `std_str_eq`, emptiness and length checks
- `/examples/std/prism_math.h`
  - arithmetic wrappers, `std_abs`, `std_min`, `std_max`, `std_clamp`, `std_pow2`
- `/examples/std/prism_io.h`
  - print/read helpers and filesystem wrappers
- `/examples/std/prism_data.h`
  - app-data oriented wrappers and `/DATA` path helpers

Usage example:

- `#include "std/prism_string.h"`
- `#include "std/prism_math.h"`
- `#include "std/prism_io.h"`
- `#include "std/prism_data.h"`

## Current Known Gaps

- No unions/enums
- No pointers
- No native IEEE-754 floating-point backend (current float support is fixed-point)
- No global variables
- No module/import system
- No separate object/link pipeline yet (includes are textual expansion)
- No dynamic array type beyond fixed-size arrays
- No struct fields of type array or nested struct yet
- No string interpolation/format library yet
- Filesystem built-ins currently use simple status returns; richer error model is pending
