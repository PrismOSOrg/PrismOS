# PrismOS

PrismOS is a small hobby operating system that boots via GRUB and runs on x86 hardware (or in QEMU). It provides a simple framebuffer console, a basic shell, and a handful of built-in commands.

The desktop BMP viewer's **Open** button uses the same mouse- and
keyboard-operated file picker as PrismIDE. File Manager shows embedded
application icons as small thumbnails when available. Existing valid desktop
apps are preserved on boot: to update an existing disk, copy the new
`BMPVIEW.APP` and `PRISMIDE.APP` from `build/APPS` or `boot/apps` on the
ISO to `/DESKTOP` while the disk is not in use. Thumbnails also work with
the previously installed File Manager.

## Build & Run

Install the build dependencies (example for Debian/Ubuntu):

```shell
sudo apt-get install build-essential nasm gcc-multilib xorriso qemu-system-x86 qemu-system-gui qemu-utils grub-common grub-pc-bin mtools dosfstools util-linux
```

Build and run:

```shell
make run           # build and boot with VHDX, e1000 user networking, and live COM1 output
```

Other useful targets:

```shell
make clean         # remove build artifacts
make run-serial-log # same setup, saving COM1 output to build/serial.log
make run-secondary # standard setup plus a separate 2 GiB FAT32 IDE disk
```

The following targets are retained as legacy, specialized launch modes:

```shell
make run-serial    # boot the raw-disk setup and mirror COM1 to your terminal
make run-vhdx      # boot the VHDX setup without the standard network device
make run-net       # boot the raw-disk setup with an e1000 user network
make run-net-serial # raw-disk network setup with COM1 debug output
make run-ac97      # attach the QEMU Intel AC'97 device (silent audio backend)
```

Clipboard sharing:
- Use `make run-serial` when launching PrismOS from a terminal. Pasting into that terminal sends host text to the guest through COM1.
- `Ctrl+C` on a selection publishes the guest text with OSC 52; terminals that support OSC 52 can place it on the host clipboard.
- The regular QEMU graphical window does not provide native clipboard sharing yet. That requires a guest-side SPICE/virtio clipboard protocol, which PrismOS does not currently implement.

Notes:
- The build uses 32-bit compilation flags (gcc -m32). Ensure you have multilib support installed.
- `make run` launches QEMU with the generated VHDX disk, an e1000 user-mode network, and live COM1 output in the terminal; it does not save a log file.
- `make run-serial-log` launches the same setup with COM1 output in `build/serial.log`.

QEMU runs enable the VMPort absolute mouse with the default standard VGA device,
so the guest pointer follows the host position instead of relying on relative
motion. On Linux, `make run` uses QEMU's GTK display in fullscreen mode; press
`Ctrl+Alt+F` to leave fullscreen and `Ctrl+Alt+G` to toggle input capture.
GTK fullscreen stretches the guest display to fill the host screen. QEMU's SDL
display can misalign the pointer when the display is scaled. Override the
display defaults with `QEMU_DISPLAY_FLAGS=...`. Other virtual machines and
physical hardware use the relative PS/2 mouse. QEMU also falls back to PS/2 if
VMPort is disabled or a different graphics device is used.

### macOS

Install Docker Desktop and QEMU (for example, `brew install qemu`), and make sure
Docker Desktop is running. On macOS, `make` and `make run` build PrismOS inside a
Debian Linux container, then `make run` launches the emulator on the Mac. This
avoids macOS's Mach-O compiler and assembler, which cannot directly produce the
ELF kernel. The container uses amd64 emulation, including on Apple silicon, so
the build may be slower there. To select a specific host QEMU executable, run
`make run QEMU=/path/to/qemu-system-x86_64` (or use `qemu-system-i386`).
QEMU starts fullscreen on macOS and scales the guest display to fit the screen
with interpolation enabled (QEMU 9.0 or newer). Override this with
`make run QEMU_DISPLAY_FLAGS=` to use a window instead.
The first build needs Docker network access to Docker Hub and Debian's package
repositories. If Docker reports a DNS or proxy error, configure Docker Desktop's
network settings and verify Docker Hub access with
`docker pull debian:bookworm-slim` before retrying `make run`.

If you want a reproducible cross-toolchain build, replace the host `gcc` invocations with an i686-elf cross-compiler and adjust the Makefile accordingly.

## Disk and partition support

PrismOS probes up to four ATA hard drives on the primary and secondary legacy
IDE channels, scans MBR primary partitions, and mounts the first valid FAT32
partition (preferring an active partition). Legacy FAT32 volumes that occupy
the whole disk are also accepted. Use `drive` to list detected drives and their
capacities, `partitions` to open the full-screen disk manager, and
`drive <index>` to switch the physical ATA drive. Drive indices are not
partition slots. In the manager, use Up/Down to select a slot, M to mount a
formatted FAT32 partition, C to create, S to shrink the mounted FAT32 partition,
D to delete (with confirmation), F to format a FAT32 primary partition
(destructive, with confirmation), R to relabel the mounted FAT32 volume, and Esc
to exit.
Shrink only reclaims an unallocated tail; move/remove data there first. Use C
afterward to create a partition in the reclaimed space. `partitions list` prints
a text overview. Shell operations are also available as `partitions mount
<slot>`, `partitions create <sizeMiB>`, `partitions shrink <slot> <reduceByMiB>`,
`partitions delete <slot>`, and `partitions rename <slot> <label>`. Creation adds an aligned FAT32-type
MBR entry but does not format it; use F in the manager to quick-format a FAT32
primary partition with the `PRISMOS` label (all contents are erased). Deletion
removes only an unmounted MBR entry and does not erase its sectors; rename
changes the currently mounted FAT32 volume label. Switching drives resets the
shell working directory to `/`; use
`cd` to navigate that drive's filesystem.

Disk discovery is non-destructive until you explicitly approve first-boot
setup. Back up data before testing on physical hardware. This initial
implementation supports MBR
and ATA LBA28 addressing; GPT, extended/logical partitions, SATA/AHCI, and
drives larger than the LBA28 addressable range are not yet supported. The QEMU
test image is created as an MBR disk with a FAT32 partition; whole-disk FAT32
images remain supported for compatibility.

If `/DATA/SETTINGS.DAT` is missing from the first detected disk, startup asks
whether to run first-boot setup. After the default apps and folders are
installed, PrismOS writes this marker; later boots skip the prompt. Answering `N`
continues to the UI without changing the disk. Answering `Y` replaces that
disk's partition layout with one FAT32 partition and installs the default
`/APPS`, `/DESKTOP`, `/DATA`, and `/DATA/APPS` content from the boot media.
This is destructive: existing files on the selected disk will be lost. Other
detected disks are not changed.

QEMU can use VHDX containers without any VHDX parsing in the kernel: QEMU
exposes the container as the same emulated IDE disk. `make run` converts the
generated raw test disk into `build/disk.vhdx` and boots from it with the
standard e1000 user-mode network. To attach an existing VHDX instead, use the
legacy targets with `QEMU_DISK_IMAGE` and `QEMU_DISK_FORMAT`, for example
`make run-vhdx QEMU_DISK_IMAGE=/path/to/disk.vhdx QEMU_DISK_FORMAT=vhdx`.
Use a disposable image for testing because PrismOS writes to mounted FAT32
volumes.

`make run-secondary` creates a sparse `build/disk-secondary.img` with a 2 GiB
MBR/FAT32 volume labeled `SECONDARY`, attaches it as the second IDE drive, and
uses the same VHDX/e1000 setup as `make run`.
In PrismOS, run `drive` to list physical drive indices, then `drive 1` to switch
to the secondary disk and confirm the prompt shows `SECONDARY:/`. Both test
images are writable and their contents persist between runs.

To edit files from the host before booting, mount the image, edit files under
`build/disk-mnt`, then unmount it before starting QEMU:

```shell
make mount-disk       # mounts the default raw image
# edit/copy files under build/disk-mnt
make unmount-disk
make run
```

For the VHDX image, use `make mount-vhdx` and `make unmount-vhdx`, then boot
with `make run-vhdx`. These mount targets use `qemu-nbd` and `sudo`; the host
needs NBD and FAT filesystem support. Never run PrismOS on the image while it
is mounted on the host, and unmount it cleanly first so changes are flushed.
QEMU run targets and `make clean` refuse to proceed while the default host mount
is active, to help prevent simultaneous access or accidental data deletion.

## Networking foundations

The initial network driver supports the QEMU-compatible Intel e1000 adapter
using PCI discovery and polled DMA rings. Start it with `make run` (or
`make run-serial-log` to save boot diagnostics over COM1). The guest requests an
IPv4 lease from DHCP at startup. Run `net` (or `net ui`) to open the full-screen
network manager. It shows live interface, address, DHCP, TCP, and traffic
status. Use Up/Down plus Enter, number keys 1-9 or 0, or the displayed shortcuts
to ping, restart DHCP, connect/send/read/close a TCP session, resolve a hostname,
fetch an HTTP page, or refresh the dashboard. Press Esc or Q to return to the shell.
`net status`, `net dhcp`, `net arp 10.0.2.2`, and `ping 10.0.2.2` remain
available as direct command-line diagnostics. The stack validates IPv4 and
transport checksums, dispatches UDP, ICMP, and TCP, and responds to ARP requests
for its leased address.

Use the Network Manager's **Resolve a hostname** action to query the DNS server
supplied by DHCP, or **Fetch an HTTP page** to issue a GET request (port 80 is
pre-filled). HTTP displays the status and a sanitized response preview. The
reusable interfaces are `dns_resolve_ipv4()` in `src/net/dns.h`, `http_get()`,
and `http_request()` in `src/net/http.h`. HTTP writes response bodies into
caller-owned bounded buffers and reports status, body length, and content type.
Requests support GET, POST, PUT, DELETE, caller-supplied headers, and bounded
streamed request bodies. The resolver has a small TTL cache. HTTP supports
Content-Length, chunked, and close-delimited response bodies, subject to fixed
memory limits. HTTPS/TLS, certificate validation, redirects, and concurrent
transfers are not implemented.

Run `pkg` to open the full-screen package manager, or `pkg list` for a shell
catalog listing. The manager validates catalog and manifest metadata, downloads
package chunks, verifies the manifest SHA-256, validates the PrismOS app header,
installs apps as `/APPS/<ID>.APP`, and can uninstall packages it installed.
Package downloads and uploads are capped at 64 KiB to fit current OS loader and
storage limits. Transfers use bounded buffers; downloads are written
incrementally to the mounted drive. FAT 8.3 filenames limit installable IDs to
eight characters without dots; packages with other IDs cannot be installed.
Package-manager repository settings, installed-package records, and local
favorites are stored under `/DATA` (legacy root-level settings are migrated).

The repository host and port default to `10.0.2.2:8080` for QEMU. Press C in
the package manager to enter a different hostname/address and HTTP port; for
WSL, enter the Windows host address reachable from the Ubuntu guest. The setting
is saved on the mounted drive and used for repository requests. The defaults can
also be changed in `src/apps/package_manager_config.h`. Start the server in
`backendapi/` with `dotnet run --urls http://0.0.0.0:8080`, then boot with
`make run`. Changing the configured repository clears the current in-memory
sign-in so a token is never sent to a different server.

Press A to open account actions. Registration, sign-in, remote favorites, own
releases, description editing, and public/account download statistics are
available there. Press P to upload a release and B to add the selected package
version to account favorites; local favorites remain available with F.
Authentication credentials are held only in RAM and sent on authenticated operations and
attributed chunk downloads. The repository currently uses unencrypted HTTP, so
credentials and tokens are exposed to anyone able to observe the network. The
UI warns before sign-in or registration; use only a trusted development
network. SHA-256 detects transfer mismatches but does not prove who published a
package. Only install software from a repository you trust.

The TCP diagnostic is a single outbound client connection: `net tcp connect
<IPv4> <port>`, `net tcp send <text>`, `net tcp read`, and `net tcp close`.
It implements a basic handshake, acknowledgements, bounded data buffering, and
retransmission. It is not a general-purpose TCP implementation: there is no
listener/server API, congestion control, window scaling, IP fragmentation,
or multiple concurrent connections. The current HTTP client inherits the
single-connection and 512-byte TCP segment/receive-buffer constraints; it polls
and drains that buffer while receiving a response.

## Command help

Run `help` for the full-screen, alphabetized command browser. Use Up/Down to
select commands, Home/End to jump through the list, type a letter to jump to a
command, and Enter to open its detailed description, syntax, parameter notes,
and example. Esc returns from details or closes the browser; Q closes it
immediately. Use `help <command>` for the same information as a short shell
summary.

PrismOS starts on the desktop, which lists the files and folders in `/DESKTOP`
in a grid, with Prev/Next controls when they do not fit on one page. Click a GUI
`.APP` to launch it, drag windows by their title bars, and click the close
button to terminate an application. Minimize hides a window without stopping
its app; maximize fills the desktop work area and the same button restores its
previous size. Double-click the title bar to maximize or restore, or drag a
maximized title bar to restore it. The top taskbar shows all open applications;
click a minimized or inactive window to show it, or click the active window to
minimize it. Some fixed-layout applications do not rearrange their controls
when maximized. Click **P** for the menu to return
to the shell (this closes desktop applications), restart, or shut down. Run
`desktop` in the shell to reopen the desktop. Escape does not exit the desktop. Other files and
folders can be browsed with File Manager, rather than opened directly from the
desktop. File Manager shows the current location and an icon-based list with
name, type, and size columns. Click an item to select it, then use Open or
Enter; Up or Backspace returns to the parent folder. Arrow keys move the
selection, including between pages; Previous and Next browse longer lists.
The toolbar provides actions for creating, renaming, deleting, and refreshing
entries. Select a file and use Cut/Copy/Paste or Ctrl+X/C/V to move or copy
files between folders; directory transfers are not supported. Ctrl+R refreshes
the current folder. New files are created
empty; use `edit <path>` in the shell to edit text. Delete requires
confirmation, and folders must be empty. Filenames use FAT32 8.3 format.
File Manager previews at most 256 bytes, with non-printable bytes shown as dots.

Settings can switch between 800x600 and 1920x1080 immediately on QEMU's standard
VGA device and VirtualBox's VBE-compatible graphics adapter when the framebuffer
and video memory support those modes. Other graphics devices retain their
bootloader-selected mode and report that live switching is unavailable.
Resolution changes last until reboot; the desktop background choice lasts until
it is changed. In Settings, choose a preset color, enter a six-digit RGB hex
color, or select a BMP with **Choose BMP**. Images are centered and cropped to
fill the screen; the BMP formats supported by the viewer are supported here too.
The selection is saved in `/DATA/BACKGRND.DAT`. Keep the image at its selected
path: if it cannot be loaded on a later startup, the desktop uses its default
color and reports the error. A failed selection or save leaves the previous
background unchanged. On an existing disk, copy the new `SETTINGS.APP` from
`build/APPS` or the ISO's `boot/apps` to `/DESKTOP` while the disk is not in use;
valid installed apps are not automatically replaced.

Desktop applications are native 32-bit user-mode executables loaded from real
files. On first boot with no `/DESKTOP` directory, the boot media installs
`TASKMNGR.APP`, `FILEMNGR.APP`, and `SETTINGS.APP` there without replacing
valid existing files. Existing disks do not need to be rebuilt; invalid bundled
packages are repaired from the boot media at startup. Once `/DESKTOP` exists,
deleting an app does not reinstall it automatically; copy a package from the
boot media's `boot/apps` directory or `build/APPS` to restore it.
To use an updated File Manager on an existing disk, copy the new
`FILEMNGR.APP` to `/DESKTOP`, replacing the installed copy; valid packages are
not upgraded automatically.
Task Manager opens an app by its lowercase filename stem, searching `/DESKTOP`
then `/APPS`, and lists desktop applications rather than kernel activities or
resident drivers. Use Previous/Next to browse its list and the taskbar arrows
to reach windows that do not fit. On an existing disk, copy the new
`TASKMNGR.APP` from `build/APPS` or the ISO's `boot/apps` to `/DESKTOP` while
the disk is not in use to update Task Manager.

Processes, user address spaces, desktop windows, PTYs, and terminal sessions
are allocated as needed instead of using fixed slot counts. Creation can still
fail when resources are exhausted or fragmented. The 32-bit kernel currently
uses only physical memory below 1 GiB for these allocations, even if more RAM
is present; process IDs and each application's address space are also finite.
Closing the desktop terminates its applications. Floating-point instructions
are not available to user processes. The desktop defaults to a blue background
until a saved selection is available.

To add an application, follow `src/apps/gui_user/task_manager.c`: implement
`_start`, build a scene using the components and services in
`src/apps/gui_user/sdk.h` and `src/apps/gui_protocol.h`, poll events, and yield
when idle. The client area is 524 by 360 pixels; scenes contain at most 24
components with printable ASCII text. Use nonzero IDs for interactive
components. Each app has a 16 KiB stack, a private writable page at
`PROCESS_DATA_ADDRESS`, and can grow a private heap with
`src/platform/process_client.h` up to 256 pages. Its linked image is read-only,
so writable global variables are rejected at link time. Wrap the linked binary in the Prism app
header with `PRISM_APP_FLAG_GUI` and place it in `/DESKTOP` to show and launch
it without registration. To supply an icon, set the header's `reserved` field
to the file offset immediately after the executable image and append a complete
uncompressed 24-bit or 32-bit BMP. Icons may be up to 256 pixels wide and 8192
pixels tall; the desktop samples them to 16 by 16 pixels. Legacy 44-byte `ICON`
metadata remains supported (the `assets/images/*.icon` files are hexadecimal
encoded metadata), and packages without a valid icon use a generic file icon.
The bundled desktop apps, including PrismIDE, embed their respective
`assets/images/*.bmp` artwork. See the Makefile packaging rules.
The older shell applications still use their existing built-in mechanism.

Open a `.BMP` file from the desktop or File Manager to launch the bitmap viewer.
The viewer supports 1-, 4-, and 8-bit indexed BMPs, plus uncompressed 16-, 24-,
and 32-bit BMPs and 16-/32-bit bitfield BMPs, including top-down images, up to
8192 by 8192 pixels. It scales images to fit its 512-by-288-pixel surface and
provides fit, 1:1, zoom, and arrow-key panning controls. RLE-compressed images
are not supported. The viewer is installed as `/DESKTOP/BMPVIEW.APP` and has a
desktop icon. Existing desktop apps are not overwritten on upgrade; replace
`/DESKTOP/BMPVIEW.APP` with `build/APPS/BMPVIEW.APP` while the disk is not in use
to receive viewer updates.

Open **PRISMIDE.APP** on the desktop to edit and build PrismCC projects. It
supports tabbed editing, lexical completion, project browsing, APP and PDR
builds, and running text projects in the IDE. Choose **PrismOS Application**
under **New** to use the [Application API](docs/PRISMOS_APPLICATION_API.md)
and build a distributable console package with scoped persistent data. See
the [PrismIDE guide](docs/PRISMIDE.md) for project formats and shortcuts.
Choose **PrismOS GUI Application** to [build a desktop app](docs/PRISMOS_GUI_APPLICATIONS.md)
with a source-editable layout, events, and a live Run window.
The original console IDE remains available.

The basic TrueType renderer accepts UTF-8 and Unicode codepoints in format-4
BMP character maps, and supports simple and XY-positioned composite outlines;
unsupported glyphs, supplementary characters, point-matched composites, and
font hinting are not supported. Desktop text uses 4x4 coverage antialiasing
blended over the underlying pixels, and window and control corners are
antialiased. The console's bitmap font, mouse cursor, and app icons remain
pixelated.
GUI apps can present a `GUI_COMPONENT_CELLS` surface and update its private
128-by-48 grid through `GUI_SERVICE_CELLS`. Each validated update applies one
nonempty horizontal span atomically; cells contain Unicode codepoints, RGB
colors, and bold, underline, or inverse attributes. Cells are 8 by 16 pixels;
glyphs missing from the bundled font are displayed as `?`. This is a fixed-size
rendering interface, not a terminal emulator. Apps can also present a
`GUI_COMPONENT_BITMAP` surface, update RGB pixel spans with `GUI_SERVICE_BITMAP`,
and read file segments through `GUI_SERVICE_READ_SEGMENT`. Apps can opt into
window resizing and receive resize events through the GUI protocol.
Run `make test-ttf test-mouse test-console-buffer test-gui-icon test-gui-cells test-gui-bitmap test-bmp`
to exercise these rendering and input components.

The kernel has an initial PTY transport in `src/platform/pty.h`. It provides
process-owned master/slave endpoints, bounded nonblocking byte queues, resize
generations, hangup notification, and endpoint cleanup on process exit. User
processes can access already-created endpoints using `src/platform/pty_client.h`
and `src/platform/pty_protocol.h`: transfers are nonblocking, limited to 256
bytes per call, and callers must retry partial writes. Failed user-buffer
validation does not consume output. `make test-pty` tests the transport. Session
creation is available to user processes through
`src/platform/terminal_session_client.h`: open an absolute `.APP` path with
the `PRISM_APP_FLAG_TERMINAL` flag, then use the returned PTY ID; the child
obtains that ID through `TERMINAL_SESSION_SELF`. Closing a session or its
owner terminates its child. Sessions are subject to available memory and
process resources. `make test-terminal-session` tests session ownership and
cleanup.

The desktop installs `TERMINAL.APP` in `/DESKTOP` and its shell executable in
`/APPS/SHELL.APP` once, without overwriting existing files. Open Terminal to
start a separate shell process; select a tab to switch sessions, use its **x**
to close it, **+** to add one, and **[]** to open another window. Use **^** and
**v** for scrollback. Each tab has its own input, history, working directory,
output, and scrollback. Drag the bottom-right corner
to resize the window; dimensions are propagated to every tab's PTY. Up to four
tabs fit in a window. Closing a tab
or window terminates its own shell processes. Existing disks keep their installed
app: to use a newer Terminal build, replace `/DESKTOP/TERMINAL.APP` with
`build/APPS/TERMINAL.APP` while the disk is not in use.

The terminal shell currently supports `about`, `append`, `cat`, `cd`, `clear`,
`delete`, `drive`, `echo`, `exit`, `help`, `ls`, `mkdir`, `partitions` (list and
mount), `pwd`, `rm`, `rmdir`, `touch`, and `write`. Other console-shell commands
and full-screen programs have not been ported. `drive <index>` and `partitions
mount <slot>` select a volume independently for each shell and reset its working
directory. The filesystem syscall (`src/platform/filesystem_protocol.h`) switches
the process's saved volume context around each serialized kernel operation and
restores the desktop's context afterward; filesystem calls are synchronous and
context switching is not IRQ-safe. Terminal dimensions are bounded to 128
columns and 48 rows. `make test-filesystem-service` tests syscall validation,
directory paging, and context switching.

`src/apps/terminal_emulator.h` exposes a caller-owned screen and scrollback
model with streaming UTF-8 decoding and a subset of ANSI cursor, character
editing, erase, color, bold, underline, and reverse-video controls. The Terminal
app uses it for each tab; wide and
combining-character layout and the full VT100/xterm control set are not
implemented. Run `make test-terminal-emulator` for its focused tests.


# Developing and Contributing to PrismOS
> [!IMPORTANT]
> All code you commit must be clean and have comments.
> For development, edit sources under `src/`, then re-run `make run`.

## Subset C Compiler (prismcc)

PrismOS includes a lightweight subset-C pipeline that targets a bytecode VM inside the OS.

Build the compiler:

```shell
make prismcc
```

Compile a program to a Prism app package:

```shell
cat > hello.c <<'EOF'
int main() {
		int a = 2 + 3;
		print("Hello from prismcc");
		print_int(a * 10);
		return 0;
}
EOF

./build/prismcc hello.c hello.app
```

Copy the generated app to PrismOS disk content (8.3 FAT name recommended), then run in PrismOS shell:

```text
/HELLO.APP
```

### Supported Subset

- One function: `int main() { ... }`
- Statements:
	- `int x = expr;`
	- `x = expr;`
	- `print("text");`
	- `print_int(expr);`
	- `return expr;`
- Expressions: integer literals, variables, `+ - * /`, unary `-`, parentheses

PrismCC also accepts script-style top-level statements; they are compiled into
an implicit `main` function and must appear before explicit function
definitions. The **in-OS** compiler also supports managed classes, interfaces,
generic classes/interfaces, constructors, access modifiers, single inheritance
and virtual/abstract methods, properties and static members:

```c
class Counter {
    public int Value { get; private set; }
    public Counter(int initial) { this.Value = initial; }
    public int Next() { this.Value = this.Value + 1; return this.Value; }
}

int main() {
    Counter counter = new Counter(3);
    print_int(counter.Next());
    return 0;
}
```

New PrismIDE GUI projects include [PrismGUI](docs/PRISMGUI.md), an
object-oriented control and event-handler library over the GUI Application API.

The `system("command arguments");` statement runs a restricted built-in
command and prints its normal PrismOS output in the guest. Only `help`, `drive`,
`partitions`, `net`, `pwd`, and `ls` are allowed; shell metacharacters such as
pipes, redirects, substitutions, and command chaining are rejected. It returns
`0` for an allowed command and `-1` for a rejected command. This is intended
for guest diagnostics, not arbitrary host shell execution.

The class example is available at
[examples/classes_prismcc.c](examples/classes_prismcc.c). Compile class sources
inside PrismOS with `cc`, or build and preview them in PrismIDE. The standalone
host compiler remains limited to the older app subset. See
[PrismCC compiler features](PRISMCC_COMPILER_FEATURES.md#classes) for class
semantics and limitations.

The compiler emits Prism app containers with a BCVM bytecode payload, and PrismOS runs them through the in-kernel bytecode VM.

## Native Compiler Inside PrismOS

PrismOS now includes an in-OS subset C compiler command:

```text
cc <input.c> <output.app|output.pdr>
```

Example flow from PrismOS shell:

```text
edit /HELLO.C
cc /HELLO.C /HELLO.APP
/HELLO.APP
```

This uses the same subset language as `prismcc` and compiles directly on the PrismOS filesystem.

### PrismCC driver modules

The in-OS compiler can also create PrismCC driver packages. A driver source defines `int driver_init()`, `void driver_poll()`, `void driver_shutdown()`, and `int main()`. Use `driver start` to run the lifecycle callbacks as a resident service, `driver list` to inspect active drivers, and `driver stop <id>` to request shutdown. `driver run` executes synchronously in the foreground through `main()`.

```text
mkdir /DRIVERS
cc /SERDRV.C /DRIVERS/SERIAL.PDR
driver start /DRIVERS/SERIAL.PDR
driver list
driver stop 1
```

`driver list` reports each resident driver's ID, lifecycle state, and package path; it prints `No resident drivers.` when none are active.

PrismCC drivers now execute in ring 3 under a separate user page directory. The BCVM interpreter and package image are user-mapped; kernel pages remain supervisor-only. Hardware, console, and per-driver state access goes through validated `int 0x80` services. User-mode CPU faults terminate the driver and the kernel cleans up its PCI and DMA resources. Direct port instructions and unsupported app-only bytecode services are denied. Resident drivers are round-robin time-sliced from the 100 Hz PIT tick; the timer requests a yield that the BCVM checks at most every 128 bytecode instructions, with a 5,000-instruction slice ceiling. Each driver has its own VM and hardware-resource context. A resident driver that polls `driver_should_stop()` will be shut down when Esc is pressed; `driver stop` is also available. Any resident PrismCC driver may export `int driver_service(int operation, int argument0, int argument1)` for synchronous app calls through `driver_service_call(driverId, operation, argument0, argument1)`; `driver_service_find(serviceType)` can auto-detect a compatible running driver. Driver-only built-ins provide COM1 serial read/write, COM1 I/O, checked kernel-registered MMIO access, PCI discovery and exclusive claiming, bounds-checked I/O and mapped MMIO BAR access, contiguous DMA buffers, persistent integer state slots, and queued legacy PCI IRQ events. A driver subscribes with `driver_pci_subscribe_irq()`, reads events with `driver_irq_read()`, services the device, then calls `driver_irq_ack()` to unmask its PIC line. Interrupt handlers only enqueue events; no driver code runs in interrupt context. Scheduling is preemptive at BCVM instruction boundaries on this single CPU, not parallel; foreground `driver run` remains synchronous. MSI/MSI-X and APIC interrupt routing are not supported. Existing `.PDR` packages must be recompiled with the in-OS `cc` command to use resident callbacks and the optional service ABI. The PrismOS FAT32 volume uses 8.3 names, so driver packages use the `.PDR` suffix. See [PRISMCC_COMPILER_FEATURES.md](PRISMCC_COMPILER_FEATURES.md), [examples/serdrv.c](examples/serdrv.c), and [examples/pci_probe_prismcc.c](examples/pci_probe_prismcc.c) for the ABI and samples; copy a source file to the PrismOS volume before compiling it. The standalone `make prismcc` host compiler remains the small app-only compiler; compile driver packages and service-using apps with PrismOS's `cc` command.

### Driver development roadmap

The goal is to make the full driver authoring loop possible inside PrismOS: edit source on the PrismOS volume, compile it with the in-OS `cc`, install and bind it to a device, and debug it with OS-provided status and logs. The stages below are ordered so diagnostics and stable interfaces arrive before adding more hardware access.

#### 1. In-OS development loop and diagnostics

- [x] Make `driver list` identify each resident package as well as its ID and state.
- [ ] Add per-driver diagnostic output and actionable failure reasons for load, initialization, runtime, and shutdown failures.
- [ ] Make the IDE explicitly support building `.PDR` packages and show compiler diagnostics at the source location.
- [ ] Provide a small, versioned driver SDK and in-OS examples for supported device APIs.

#### 2. Package metadata and device management

- [ ] Define a versioned driver package manifest with a driver name, ABI version, supported device IDs, and required capabilities.
- [ ] Add a kernel-owned device registry and bind matching drivers automatically instead of requiring users to choose a package path.
- [ ] Report device identity, bound driver, resource ownership, and bind failures through shell commands.
- [ ] Add safe unload/reload behavior and explicit dependency handling.

#### 3. Useful, reusable device APIs

- [ ] Replace device-specific examples as the only integration pattern with documented subsystem APIs for device discovery, events, timers, and services.
- [ ] Expand bus, interrupt, and DMA support with capability checks and clear limits; preserve isolation rather than exposing unrestricted hardware access.
- [ ] Add practical driver targets incrementally (for example, storage, network, and input) behind stable OS interfaces.
- [ ] Specify typed service interfaces and error codes instead of relying only on generic integer operation/argument tuples.

#### 4. Driver-language and toolchain improvements

- [ ] Fill the documented PrismCC language gaps needed by real drivers, prioritizing enums, reusable modules, and safe device descriptor/register layouts.
- [ ] Design any pointer support as checked VM memory access; do not grant drivers raw kernel pointers or unrestricted physical access.
- [ ] Improve compiler diagnostics, resource-limit reporting, ABI validation, and compatibility checks for old packages.
- [ ] Keep compilation and packaging in PrismOS; host-side tools may assist development but must not be required to produce a working driver package.

#### 5. Validation and compatibility

- [ ] Add repeatable tests for package validation, device matching, resource cleanup, driver faults, stop/reload, and API bounds.
- [ ] Maintain QEMU-based examples and a supported-device matrix so each new API has a runnable in-OS test.
- [ ] Document security boundaries, ABI compatibility, and unsupported hardware features alongside each API.

**Current implementation:** stage 1 has started. `driver list` now displays each resident package path and clearly reports an empty driver list; the remaining boxes are planned work, not implemented yet.

The AC'97 example targets QEMU's Intel `8086:2415` device. Run `make run-piano` to build the ISO, create a fresh dedicated `build/piano-disk.img`, copy the driver and piano sources onto it, boot QEMU with AC'97, and automatically compile and launch the piano. This leaves the normal `build/disk.img` untouched; the dedicated piano image is recreated each time. Hold `Z X C V B N M ,` or `S D G H J` to sustain a note until the key is released; press Escape to exit. Audio is silent by default; set `QEMU_AUDIO_BACKEND=alsa` or `QEMU_AUDIO_BACKEND=pa` if that backend is available on the host and audible output is wanted. `make run-ac97` remains available for manual driver testing.

## Built-in Banking App

PrismOS now auto-installs a built-in banking app package at boot:

- `/APPS/BANK.APP`

Run it from the shell with:

```text
/APPS/BANK.APP
```

The app stores accounts locally in:

- `/DATA/BANK/ACCOUNTS.DB`

Each account record contains username, password, and balance, and supports login, deposit, and withdrawal.

## Built-in C++ Applications

Create a new kernel-linked built-in with one command:

```sh
make new-builtin NAME=weather ID=WEATHER
```

The command creates the C++ source and `.hpp`, registers the app in the build,
runtime dispatcher, and `/APPS` package installer. Edit the generated source
and run `make kernel.elf`. See
[src/apps/builtins/BUILTIN_APPS.md](src/apps/builtins/BUILTIN_APPS.md) for the
short reference.

## Program Data Folder

PrismOS now creates a dedicated program-data folder during boot:

- `/DATA`
- `/DATA/APPS`

Application code should store app data under `/DATA` instead of mixing data with app binaries under `/APPS`.

For PrismCC apps, you can use the new stdlib header:

- `#include "std/prism_data.h"`

This header provides wrappers for filesystem operations oriented around app data paths.
