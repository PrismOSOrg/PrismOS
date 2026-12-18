CC=gcc
LD=gcc

CPPFLAGS=-Isrc -I$(BUILD)
CFLAGS=-m32 -ffreestanding -O2 -Wall -Wextra -fno-stack-protector -fno-pic -fno-pie
CXXFLAGS=-m32 -ffreestanding -O2 -Wall -Wextra -fno-stack-protector -fno-pic -fno-pie \
	-fno-exceptions -fno-rtti -fno-use-cxa-atexit -fno-threadsafe-statics -fno-builtin
LDFLAGS=-m32 -T boot/linker.ld -ffreestanding -nostdlib -no-pie -Wl,--build-id=none

BUILD=build
ISO_DIR=$(BUILD)/isodir
DISK_MOUNT_POINT ?= $(BUILD)/disk-mnt

HOST_OS := $(shell uname -s)
QEMU ?= $(shell if command -v qemu-system-x86_64 >/dev/null 2>&1; then echo qemu-system-x86_64; else echo qemu-system-i386; fi)
QEMU_DISK_IMAGE ?= $(BUILD)/disk.img
QEMU_DISK_FORMAT ?= raw
QEMU_AUDIO_BACKEND ?= none
PIANO_DISK_IMAGE=$(BUILD)/piano-disk.img
QEMU_FLAGS=-machine vmport=on -boot order=d -cdrom $(BUILD)/os.iso \
	-drive file=$(QEMU_DISK_IMAGE),format=$(QEMU_DISK_FORMAT),if=ide,index=0,media=disk \
	-monitor none $(QEMU_DISPLAY_FLAGS)

.PHONY: all run run-serial run-serial-log run-vhdx run-secondary run-net run-net-serial run-ac97 run-piano check-disk-unmounted mount-disk unmount-disk mount-vhdx unmount-vhdx prismcc new-builtin test-ttf test-mouse test-first-boot test-console-buffer test-gui-icon test-gui-cells test-gui-bitmap test-gui-desktop-buttons test-gui-file-manager test-gui-file-dialog test-gui-ide-save-as test-bmp test-pty test-terminal-session test-terminal-emulator test-filesystem-service test-prismcc-diagnostic clean mac-build-image mac-build mac-run-build
.DELETE_ON_ERROR:

ifeq ($(HOST_OS),Darwin)
MAC_BUILD_IMAGE ?= prismos-build:latest
MAC_DOCKER_RUN = docker run --platform linux/amd64 --rm -v "$(CURDIR):/workspace" -w /workspace $(MAC_BUILD_IMAGE)
QEMU_DISPLAY_FLAGS ?= -display cocoa,full-screen=on,zoom-to-fit=on,zoom-interpolation=on

all: mac-build

mac-build-image:
	@if ! command -v docker >/dev/null 2>&1; then \
		echo "Docker is required to build PrismOS on macOS; install and start Docker Desktop." >&2; \
		exit 1; \
	fi
	@if ! docker info >/dev/null 2>&1; then \
		echo "Docker Desktop is not running; start it before building PrismOS." >&2; \
		exit 1; \
	fi
	docker build --platform linux/amd64 -f tools/Dockerfile.build -t $(MAC_BUILD_IMAGE) tools

mac-build: mac-build-image
	$(MAC_DOCKER_RUN) make os.iso

mac-run-build: mac-build-image
	$(MAC_DOCKER_RUN) make os.iso $(BUILD)/disk.vhdx

RUN_BUILD_TARGETS = check-disk-unmounted mac-run-build
else
all: os.iso
RUN_BUILD_TARGETS = check-disk-unmounted os.iso $(BUILD)/disk.vhdx
ifeq ($(HOST_OS),Linux)
QEMU_DISPLAY_FLAGS ?= -display gtk,full-screen=on
else
QEMU_DISPLAY_FLAGS ?=
endif
endif

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/prism_gui_source.inc: src/apps/prismcc_lib/PRISMGUI.H | $(BUILD)
	python3 -c 'import json,pathlib,sys; p=pathlib.Path(sys.argv[1]); pathlib.Path(sys.argv[2]).write_text("const char ide_gui_library[] =\n" + "\n".join(json.dumps(line) for line in p.read_text(encoding="ascii").splitlines(keepends=True)) + ";\n", encoding="ascii")' "$<" "$@"

# -------------------------
# Core objects
# -------------------------
CORE_OBJS = \
$(BUILD)/boot.o \
$(BUILD)/kernel.o \
$(BUILD)/console.o \
$(BUILD)/bochs_display.o \
$(BUILD)/psf_font.o \
$(BUILD)/ttf_font.o \
$(BUILD)/font_roboto.o \
$(BUILD)/keyboard.o \
$(BUILD)/mouse.o \
$(BUILD)/mouse_queue.o \
$(BUILD)/serial.o \
$(BUILD)/comport.o \
$(BUILD)/log.o \
$(BUILD)/shell.o \
$(BUILD)/command.o \
$(BUILD)/font_psf.o \
$(BUILD)/string.o \
$(BUILD)/clipboard.o

# -------------------------
# Systems
# -------------------------
INTERRUPT_OBJS = \
$(BUILD)/gdt.o \
$(BUILD)/pic.o \
$(BUILD)/isr_stubs.o \
$(BUILD)/idt.o \
$(BUILD)/irq.o \
$(BUILD)/interrupts.o \
$(BUILD)/user_mode.o \
$(BUILD)/process.o \
$(BUILD)/pty.o \
$(BUILD)/pty_service.o \
$(BUILD)/terminal_session.o \
$(BUILD)/terminal_session_service.o \
$(BUILD)/filesystem_service.o \
$(BUILD)/user_mode_entry.o \
$(BUILD)/ringbuf.o

MEMORY_OBJS = \
$(BUILD)/pmm.o \
$(BUILD)/paging.o

DRIVER_OBJS = \
$(BUILD)/driver_api.o \
$(BUILD)/pci.o

NETWORK_OBJS = \
$(BUILD)/network.o \
$(BUILD)/ethernet.o \
$(BUILD)/arp.o \
$(BUILD)/ipv4.o \
$(BUILD)/udp.o \
$(BUILD)/dhcp.o \
$(BUILD)/dns.o \
$(BUILD)/icmp.o \
$(BUILD)/tcp.o \
$(BUILD)/http.o \
$(BUILD)/e1000.o

FS_OBJS = \
$(BUILD)/blockdev.o \
$(BUILD)/partition_manager.o \
$(BUILD)/fat32.o \
$(BUILD)/vfs.o \
$(BUILD)/volume_context.o

BUILTIN_APP_OBJS = \
$(patsubst src/apps/builtins/%.cpp,$(BUILD)/%.o,$(wildcard src/apps/builtins/*_app.cpp))

APP_OBJS = \
$(BUILD)/app_loader.o \
$(BUILD)/desktop_install.o \
$(BUILD)/app_runtime.o \
$(BUILD)/bytecode_vm.o \
$(BUILD)/application_data.o \
$(BUILD)/application_gui.o \
$(BUILD)/gui_desktop.o \
$(BUILD)/desktop_background.o \
$(BUILD)/ide_model.o \
$(BUILD)/gui_cells.o \
$(BUILD)/gui_bitmap.o \
$(BUILD)/gui_icon.o \
$(BUILD)/bmp.o \
$(BUILD)/user_driver_vm.o \
$(BUILD)/prismcc_runtime.o \
$(BUILD)/help_app.o \
$(BUILD)/partition_manager_app.o \
$(BUILD)/network_manager_app.o \
$(BUILD)/package_manager.o \
$(BUILD)/package_manager_app.o \
$(BUILD)/package_api.o \
$(BUILD)/sha256.o \
$(BUILD)/app_manager.o

# -------------------------
# Compile rules
# -------------------------
$(BUILD)/%.o: boot/%.s | $(BUILD)
	gcc -m32 -c $< -o $@

$(BUILD)/kernel.o: src/kernel.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/debug/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/display/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/input/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/comport/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/shell/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/commands/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/filesystem/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/filesystem/fat32/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/net/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/e1000.o: src/net/drivers/e1000.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/apps/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%_app.o: src/apps/builtins/%_app.cpp $(wildcard src/apps/builtins/*.hpp) | $(BUILD)
	g++ $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

new-builtin:
	python3 tools/new_builtin_app.py NAME="$(NAME)" ID="$(ID)"

$(BUILD)/user_driver_vm.o: src/apps/user_driver_vm.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -fno-inline -fno-jump-tables \
		-fno-tree-switch-conversion -fno-builtin -c $< -o $@

$(BUILD)/%.o: src/platform/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/interrupts/%.s | $(BUILD)
	gcc -m32 -c $< -o $@

$(BUILD)/%.o: src/interrupts/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/memory/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/driver_api.o: src/drivers/driver_api.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/util/%.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/string.o: src/util/string.c | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/font_psf.o: assets/fonts/cp850-8x16.psf | $(BUILD)
	objcopy -I binary -O elf32-i386 -B i386 $< $@

$(BUILD)/font_roboto.o: assets/fonts/Roboto-Regular.ttf | $(BUILD)
	objcopy -I binary -O elf32-i386 -B i386 $< $@

$(BUILD)/user_driver_vm.o $(BUILD)/user_mode.o $(BUILD)/process.o: src/platform/user_mode.h
$(BUILD)/user_driver_vm.o $(BUILD)/user_mode.o $(BUILD)/process.o $(BUILD)/paging.o: src/memory/paging.h
$(BUILD)/process.o $(BUILD)/user_mode.o $(BUILD)/pty.o $(BUILD)/pty_service.o $(BUILD)/terminal_session.o: src/platform/process.h
$(BUILD)/process.o $(BUILD)/user_mode.o $(BUILD)/pty.o $(BUILD)/pty_service.o $(BUILD)/terminal_session.o: src/platform/pty.h src/platform/pty_protocol.h
$(BUILD)/process.o $(BUILD)/user_mode.o $(BUILD)/terminal_session.o $(BUILD)/terminal_session_service.o: src/platform/terminal_session.h src/platform/terminal_session_protocol.h
$(BUILD)/user_mode.o $(BUILD)/filesystem_service.o: src/platform/filesystem_protocol.h src/platform/filesystem_service.h
$(BUILD)/blockdev.o $(BUILD)/partition_manager.o $(BUILD)/fat32.o $(BUILD)/vfs.o $(BUILD)/volume_context.o \
$(BUILD)/process.o $(BUILD)/filesystem_service.o: src/filesystem/volume_context.h src/filesystem/blockdev.h \
	src/filesystem/fat32/fat32.h src/filesystem/partition_manager.h
$(BUILD)/gui_desktop.o $(BUILD)/desktop_background.o $(BUILD)/gui_cells.o $(BUILD)/gui_bitmap.o: src/apps/gui_protocol.h
$(BUILD)/gui_desktop.o $(BUILD)/gui_cells.o $(BUILD)/gui_bitmap.o: src/apps/gui_cells.h src/apps/gui_bitmap.h
$(BUILD)/gui_desktop.o: src/apps/ide_model.h src/apps/prismcc_runtime.h src/input/keyboard.h
$(BUILD)/gui_desktop.o $(BUILD)/desktop_background.o: src/apps/desktop_background.h
$(BUILD)/gui_desktop.o $(BUILD)/bytecode_vm.o: src/apps/bytecode_vm.h src/apps/bytecode_preview.h src/apps/app_format.h
$(BUILD)/gui_desktop.o: src/platform/process.h
$(BUILD)/gui_desktop.o $(BUILD)/bytecode_vm.o $(BUILD)/application_gui.o: src/apps/application_gui.h src/apps/gui_protocol.h
$(BUILD)/gui_ide.o: src/apps/bytecode_preview.h
$(BUILD)/ide_model.o $(BUILD)/gui_ide.o: src/apps/ide_model.h src/apps/gui_protocol.h
$(BUILD)/ide_model.o: $(BUILD)/prism_gui_source.inc
$(BUILD)/prismcc_runtime.o: src/apps/prismcc_runtime.h src/filesystem/vfs.h
$(BUILD)/prismcc_runtime.o $(BUILD)/bytecode_vm.o $(BUILD)/user_driver_vm.o: src/apps/app_format.h
$(BUILD)/prismcc_runtime.o $(BUILD)/bytecode_vm.o $(BUILD)/application_data.o $(BUILD)/application_gui.o $(BUILD)/ide_model.o $(BUILD)/gui_ide.o: src/apps/application_api.h
$(BUILD)/application_gui.o: src/input/keyboard.h
$(BUILD)/application_data.o: src/filesystem/vfs.h
$(BUILD)/app_runtime.o $(BUILD)/app_manager.o: src/apps/app_runtime.h
$(BUILD)/keyboard.o: src/input/keyboard.h
$(BUILD)/gui_desktop.o $(BUILD)/desktop_background.o $(BUILD)/bmp.o: src/apps/bmp.h
$(BUILD)/app_manager.o $(BUILD)/terminal_session_service.o: src/apps/app_format.h
$(BUILD)/desktop_install.o: src/apps/app_loader.h src/apps/app_format.h

$(BUILD)/gui_sdk.o: src/apps/gui_user/sdk.c src/apps/gui_user/sdk.h src/apps/gui_protocol.h | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -fno-asynchronous-unwind-tables -c $< -o $@

$(BUILD)/gui_%.o: src/apps/gui_user/%.c src/apps/gui_user/sdk.h src/apps/gui_protocol.h | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -fno-asynchronous-unwind-tables -c $< -o $@

$(BUILD)/gui_terminal.o: src/apps/terminal_emulator.h src/platform/process_client.h src/platform/process.h \
	src/platform/pty_client.h src/platform/pty_protocol.h src/platform/terminal_session_client.h \
	src/platform/terminal_session_protocol.h src/input/keyboard.h

$(BUILD)/gui_%.elf: $(BUILD)/gui_%.o $(BUILD)/gui_sdk.o boot/gui_app.ld
	gcc -m32 -nostdlib -no-pie -Wl,--build-id=none -T boot/gui_app.ld $< $(BUILD)/gui_sdk.o -o $@

$(BUILD)/gui_terminal_emulator.o: src/apps/terminal_emulator.c src/apps/terminal_emulator.h | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -fno-asynchronous-unwind-tables -c $< -o $@

$(BUILD)/terminal_shell.o: src/shell/terminal_shell.c src/platform/filesystem_client.h src/platform/filesystem_protocol.h src/platform/pty_client.h src/platform/pty_protocol.h src/platform/terminal_session_client.h src/platform/terminal_session_protocol.h src/apps/gui_user/sdk.h | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -fno-asynchronous-unwind-tables -c $< -o $@

$(BUILD)/terminal_shell.elf: $(BUILD)/terminal_shell.o $(BUILD)/gui_sdk.o boot/gui_app.ld
	gcc -m32 -nostdlib -no-pie -Wl,--build-id=none -T boot/gui_app.ld $(BUILD)/terminal_shell.o $(BUILD)/gui_sdk.o -o $@

$(BUILD)/terminal_shell.bin: $(BUILD)/terminal_shell.elf
	objcopy -O binary $< $@

$(BUILD)/gui_terminal.elf: $(BUILD)/gui_terminal.o $(BUILD)/gui_sdk.o $(BUILD)/gui_terminal_emulator.o boot/gui_app.ld
	gcc -m32 -nostdlib -no-pie -Wl,--build-id=none -T boot/gui_app.ld $(BUILD)/gui_terminal.o $(BUILD)/gui_sdk.o $(BUILD)/gui_terminal_emulator.o -o $@

$(BUILD)/gui_bmp_viewer.o: src/apps/bmp.h src/platform/process_client.h src/platform/process.h src/input/keyboard.h

$(BUILD)/gui_bmp.o: src/apps/bmp.c src/apps/bmp.h | $(BUILD)
	gcc $(CPPFLAGS) $(CFLAGS) -fno-asynchronous-unwind-tables -c $< -o $@

$(BUILD)/gui_bmp_viewer.o $(BUILD)/gui_ide.o $(BUILD)/gui_settings.o $(BUILD)/gui_file_dialog.o: src/apps/gui_user/file_dialog.h

$(BUILD)/gui_settings.elf: $(BUILD)/gui_settings.o $(BUILD)/gui_sdk.o $(BUILD)/gui_file_dialog.o boot/gui_app.ld
	gcc -m32 -nostdlib -no-pie -Wl,--build-id=none -T boot/gui_app.ld $(BUILD)/gui_settings.o $(BUILD)/gui_sdk.o $(BUILD)/gui_file_dialog.o -o $@

$(BUILD)/gui_bmp_viewer.elf: $(BUILD)/gui_bmp_viewer.o $(BUILD)/gui_sdk.o $(BUILD)/gui_bmp.o $(BUILD)/gui_file_dialog.o boot/gui_app.ld
	gcc -m32 -nostdlib -no-pie -Wl,--build-id=none -T boot/gui_app.ld $(BUILD)/gui_bmp_viewer.o $(BUILD)/gui_sdk.o $(BUILD)/gui_bmp.o $(BUILD)/gui_file_dialog.o -o $@

$(BUILD)/gui_ide.o: src/input/keyboard.h src/platform/process_client.h

$(BUILD)/gui_ide.elf: $(BUILD)/gui_ide.o $(BUILD)/gui_sdk.o $(BUILD)/ide_model.o $(BUILD)/gui_file_dialog.o boot/gui_app.ld
	gcc -m32 -nostdlib -no-pie -Wl,--build-id=none -T boot/gui_app.ld $(BUILD)/gui_ide.o $(BUILD)/gui_sdk.o $(BUILD)/ide_model.o $(BUILD)/gui_file_dialog.o -o $@

$(BUILD)/gui_%.bin: $(BUILD)/gui_%.elf
	objcopy -O binary $< $@

$(BUILD)/APPS/TASKMNGR.APP: $(BUILD)/gui_task_manager.bin assets/images/taskmngr.bmp | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); icon=open(sys.argv[3],'rb').read(); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,2,0,len(data),20+len(data))+data+icon)" "$<" "$@" "assets/images/taskmngr.bmp"

$(BUILD)/APPS/FILEMNGR.APP: $(BUILD)/gui_file_manager.bin assets/images/filemngr.bmp | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); icon=open(sys.argv[3],'rb').read(); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,2,0,len(data),20+len(data))+data+icon)" "$<" "$@" "assets/images/filemngr.bmp"

$(BUILD)/APPS/SETTINGS.APP: $(BUILD)/gui_settings.bin assets/images/settings.bmp | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); icon=open(sys.argv[3],'rb').read(); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,2,0,len(data),20+len(data))+data+icon)" "$<" "$@" "assets/images/settings.bmp"

$(BUILD)/APPS/TERMINAL.APP: $(BUILD)/gui_terminal.bin assets/images/terminal.bmp | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); icon=open(sys.argv[3],'rb').read(); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,2,0,len(data),20+len(data))+data+icon)" "$<" "$@" "assets/images/terminal.bmp"

$(BUILD)/APPS/BMPVIEW.APP: $(BUILD)/gui_bmp_viewer.bin assets/images/bmpview.bmp | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); icon=open(sys.argv[3],'rb').read(); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,2,0,len(data),20+len(data))+data+icon)" "$<" "$@" "assets/images/bmpview.bmp"

$(BUILD)/APPS/PRISMIDE.APP: $(BUILD)/gui_ide.bin assets/images/prismide.bmp | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); icon=open(sys.argv[3],'rb').read(); icon[:2] == b'BM' or sys.exit('PrismIDE icon must be a BMP, not a renamed image'); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,2,0,len(data),20+len(data))+data+icon)" "$<" "$@" "assets/images/prismide.bmp"

$(BUILD)/APPS/SHELL.APP: $(BUILD)/terminal_shell.bin | $(BUILD)/APPS
	python3 -c "import struct,sys; data=open(sys.argv[1],'rb').read(); open(sys.argv[2],'wb').write(struct.pack('<IHHIII',0x50524953,1,4,0,len(data),0)+data)" "$<" "$@"

$(BUILD)/ttf_font_test: tests/ttf_font_test.c src/display/ttf_font.c src/display/ttf_font.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/ttf_font_test.c src/display/ttf_font.c -o $@

HOST_CC ?= cc
$(BUILD)/prismcc_diagnostic_test: tests/prismcc_diagnostic_test.c src/apps/prismcc_runtime.c src/apps/ide_model.c src/apps/prismcc_runtime.h src/apps/app_format.h src/apps/application_api.h src/apps/ide_model.h src/apps/gui_protocol.h $(BUILD)/prism_gui_source.inc | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc -I$(BUILD) $(filter %.c,$^) -o $@

test-prismcc-diagnostic: $(BUILD)/prismcc_diagnostic_test
	$(BUILD)/prismcc_diagnostic_test

.PHONY: test-ide test-fat32-replace test-prismcc-oop test-bytecode-preview test-user-driver-validation test-user-driver-vm
$(BUILD)/prismcc_oop_test: tests/prismcc_oop_test.c tests/bytecode_preview_test.c tests/host_pmm_stub.h examples/classes_prismcc.c docs/PRISMGUI.md src/apps/prismcc_runtime.c src/apps/bytecode_vm.c src/apps/application_data.c src/apps/application_gui.c src/apps/ide_model.c src/apps/prismcc_runtime.h src/apps/bytecode_vm.h src/apps/bytecode_preview.h src/apps/app_format.h src/apps/application_gui.h src/apps/application_api.h src/apps/gui_protocol.h $(BUILD)/prism_gui_source.inc | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -Isrc -I$(BUILD) $(filter-out tests/bytecode_preview_test.c examples/classes_prismcc.c,$(filter %.c,$^)) -Wl,--gc-sections -o $@

test-prismcc-oop: $(BUILD)/prismcc_oop_test
	$(BUILD)/prismcc_oop_test

$(BUILD)/bytecode_preview_test: tests/bytecode_preview_test.c tests/host_pmm_stub.h src/apps/bytecode_vm.c src/apps/application_data.c src/apps/application_gui.c src/apps/application_api.h src/apps/application_gui.h src/apps/gui_protocol.h src/apps/bytecode_vm.h src/apps/bytecode_preview.h src/apps/app_format.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -Isrc $(filter %.c,$^) -Wl,--gc-sections -o $@

test-bytecode-preview: $(BUILD)/bytecode_preview_test
	$(BUILD)/bytecode_preview_test

$(BUILD)/user_driver_vm_validation_test: tests/user_driver_vm_validation_test.c src/apps/prismcc_runtime.c src/apps/prismcc_runtime.h src/apps/user_driver_vm.c src/apps/user_driver_vm.h src/apps/app_format.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -Isrc tests/user_driver_vm_validation_test.c src/apps/prismcc_runtime.c -Wl,--gc-sections -o $@

test-user-driver-validation: $(BUILD)/user_driver_vm_validation_test
	$(BUILD)/user_driver_vm_validation_test

test-user-driver-vm: test-user-driver-validation

$(BUILD)/ide_model_test: tests/ide_model_test.c src/apps/ide_model.c src/apps/ide_model.h src/apps/gui_protocol.h src/apps/application_api.h $(BUILD)/prism_gui_source.inc | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc -I$(BUILD) tests/ide_model_test.c src/apps/ide_model.c -o $@

test-ide: $(BUILD)/ide_model_test
	$(BUILD)/ide_model_test

$(BUILD)/fat32_replace_test: tests/fat32_replace_test.c src/filesystem/fat32/fat32.c src/filesystem/fat32/fat32.h src/filesystem/blockdev.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/fat32_replace_test.c src/filesystem/fat32/fat32.c -o $@

test-fat32-replace: $(BUILD)/fat32_replace_test
	$(BUILD)/fat32_replace_test

test-ttf: $(BUILD)/ttf_font_test
	$(BUILD)/ttf_font_test assets/fonts/Roboto-Regular.ttf

$(BUILD)/mouse_queue_test: tests/mouse_queue_test.c src/input/mouse_queue.c src/input/mouse_queue.h src/input/mouse.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/mouse_queue_test.c src/input/mouse_queue.c -o $@

test-mouse: $(BUILD)/mouse_queue_test
	$(BUILD)/mouse_queue_test

$(BUILD)/partition_manager_first_boot_test: tests/partition_manager_first_boot_test.c src/filesystem/partition_manager.c src/filesystem/partition_manager.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -Isrc tests/partition_manager_first_boot_test.c src/filesystem/partition_manager.c -Wl,--gc-sections -o $@

test-first-boot: $(BUILD)/partition_manager_first_boot_test
	$(BUILD)/partition_manager_first_boot_test

$(BUILD)/console_buffer_test: tests/console_buffer_test.c src/display/console.c src/display/console.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/console_buffer_test.c src/display/console.c -o $@

test-console-buffer: $(BUILD)/console_buffer_test
	$(BUILD)/console_buffer_test

$(BUILD)/gui_icon_test: tests/gui_icon_test.c src/apps/gui_icon.c src/apps/gui_icon.h src/apps/app_format.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_icon_test.c src/apps/gui_icon.c -o $@

test-gui-icon: $(BUILD)/gui_icon_test
	$(BUILD)/gui_icon_test

$(BUILD)/gui_cells_test: tests/gui_cells_test.c src/apps/gui_cells.c src/apps/gui_cells.h src/apps/gui_protocol.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_cells_test.c src/apps/gui_cells.c -o $@

test-gui-cells: $(BUILD)/gui_cells_test
	$(BUILD)/gui_cells_test

$(BUILD)/gui_bitmap_test: tests/gui_bitmap_test.c src/apps/gui_bitmap.c src/apps/gui_bitmap.h src/apps/gui_protocol.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_bitmap_test.c src/apps/gui_bitmap.c -o $@

test-gui-bitmap: $(BUILD)/gui_bitmap_test
	$(BUILD)/gui_bitmap_test

$(BUILD)/gui_desktop_buttons_test: tests/gui_desktop_buttons_test.c tests/host_pmm_stub.h src/apps/gui_desktop.c src/apps/desktop_background.h src/apps/gui_protocol.h src/apps/gui_icon.c src/apps/bmp.c src/apps/application_gui.c | $(BUILD)
	$(HOST_CC) $(if $(filter Darwin,$(HOST_OS)),-arch x86_64) -std=c11 -O2 -Wall -Wextra -fno-builtin -ffunction-sections -fdata-sections -Isrc tests/gui_desktop_buttons_test.c src/apps/gui_icon.c src/apps/bmp.c src/apps/application_gui.c -Xlinker $(if $(filter Darwin,$(HOST_OS)),-dead_strip,--gc-sections) -o $@

test-gui-desktop-buttons: $(BUILD)/gui_desktop_buttons_test
	$(BUILD)/gui_desktop_buttons_test

$(BUILD)/gui_task_manager_test: tests/gui_task_manager_test.c src/apps/gui_user/task_manager.c src/apps/gui_user/sdk.h src/apps/gui_protocol.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_task_manager_test.c -o $@

.PHONY: test-gui-task-manager
test-gui-task-manager: $(BUILD)/gui_task_manager_test
	$(BUILD)/gui_task_manager_test

$(BUILD)/desktop_background_test: tests/desktop_background_test.c tests/host_pmm_stub.h src/apps/desktop_background.c src/apps/desktop_background.h src/apps/gui_protocol.h src/apps/bmp.c src/apps/bmp.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -fno-builtin -Isrc tests/desktop_background_test.c src/apps/desktop_background.c src/apps/bmp.c -o $@

.PHONY: test-desktop-background
test-desktop-background: $(BUILD)/desktop_background_test
	$(BUILD)/desktop_background_test

$(BUILD)/gui_settings_test: tests/gui_settings_test.c src/apps/gui_user/settings.c src/apps/gui_user/file_dialog.c src/apps/gui_user/file_dialog.h src/apps/gui_user/sdk.h src/apps/gui_protocol.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_settings_test.c src/apps/gui_user/file_dialog.c -o $@

.PHONY: test-gui-settings
test-gui-settings: $(BUILD)/gui_settings_test
	$(BUILD)/gui_settings_test

$(BUILD)/gui_file_manager_test: tests/gui_file_manager_test.c src/apps/gui_user/file_manager.c src/apps/gui_user/sdk.h src/apps/gui_protocol.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_file_manager_test.c -o $@

test-gui-file-manager: $(BUILD)/gui_file_manager_test
	$(BUILD)/gui_file_manager_test

$(BUILD)/gui_file_dialog_test: tests/gui_file_dialog_test.c src/apps/gui_user/file_dialog.c src/apps/gui_user/file_dialog.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/gui_file_dialog_test.c -o $@

test-gui-file-dialog: $(BUILD)/gui_file_dialog_test
	$(BUILD)/gui_file_dialog_test

$(BUILD)/gui_ide_save_as_test: tests/gui_ide_save_as_test.c src/apps/gui_user/ide.c src/apps/ide_model.c src/apps/gui_user/file_dialog.c src/apps/gui_user/file_dialog.h $(BUILD)/prism_gui_source.inc | $(BUILD)
	$(HOST_CC) $(if $(filter Darwin,$(HOST_OS)),-arch x86_64) -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -Isrc -I$(BUILD) tests/gui_ide_save_as_test.c src/apps/ide_model.c src/apps/gui_user/file_dialog.c -Xlinker $(if $(filter Darwin,$(HOST_OS)),-dead_strip,--gc-sections) -o $@

test-gui-ide-save-as: $(BUILD)/gui_ide_save_as_test
	$(BUILD)/gui_ide_save_as_test

$(BUILD)/bmp_test: tests/bmp_test.c src/apps/bmp.c src/apps/bmp.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/bmp_test.c src/apps/bmp.c -o $@

test-bmp: $(BUILD)/bmp_test
	$(BUILD)/bmp_test

$(BUILD)/filesystem_service_test: tests/filesystem_service_test.c src/platform/filesystem_service.c src/platform/filesystem_service.h src/platform/filesystem_protocol.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/filesystem_service_test.c src/platform/filesystem_service.c -o $@

test-filesystem-service: $(BUILD)/filesystem_service_test
	$(BUILD)/filesystem_service_test

$(BUILD)/pty_test: tests/pty_test.c tests/host_pmm_stub.h src/platform/pty.c src/platform/pty_service.c src/platform/pty.h src/platform/pty_protocol.h src/platform/process.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/pty_test.c src/platform/pty.c src/platform/pty_service.c -o $@

test-pty: $(BUILD)/pty_test
	$(BUILD)/pty_test

$(BUILD)/terminal_session_test: tests/terminal_session_test.c tests/host_pmm_stub.h src/platform/terminal_session.c src/platform/terminal_session_service.c src/platform/terminal_session.h src/platform/terminal_session_protocol.h src/platform/pty.c src/platform/pty.h src/platform/process.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/terminal_session_test.c src/platform/terminal_session.c src/platform/terminal_session_service.c src/platform/pty.c -o $@

test-terminal-session: $(BUILD)/terminal_session_test
	$(BUILD)/terminal_session_test

$(BUILD)/terminal_emulator_test: tests/terminal_emulator_test.c src/apps/terminal_emulator.c src/apps/terminal_emulator.h | $(BUILD)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Isrc tests/terminal_emulator_test.c src/apps/terminal_emulator.c -o $@

test-terminal-emulator: $(BUILD)/terminal_emulator_test
	$(BUILD)/terminal_emulator_test

# -------------------------
# Link kernel
# -------------------------
KERNEL_OBJS = \
$(CORE_OBJS) \
$(INTERRUPT_OBJS) \
$(MEMORY_OBJS) \
$(DRIVER_OBJS) \
$(NETWORK_OBJS) \
$(FS_OBJS) \
$(BUILTIN_APP_OBJS) \
$(APP_OBJS)

kernel.elf: $(KERNEL_OBJS) boot/linker.ld
	gcc $(LDFLAGS) $(KERNEL_OBJS) -o $(BUILD)/kernel.elf

# -------------------------
# ISO
# -------------------------
GUI_APP_OUTPUTS = $(BUILD)/APPS/TASKMNGR.APP $(BUILD)/APPS/FILEMNGR.APP $(BUILD)/APPS/SETTINGS.APP \
	$(BUILD)/APPS/TERMINAL.APP $(BUILD)/APPS/SHELL.APP $(BUILD)/APPS/BMPVIEW.APP $(BUILD)/APPS/PRISMIDE.APP

os.iso: kernel.elf boot/grub.cfg $(GUI_APP_OUTPUTS)
	mkdir -p $(ISO_DIR)/boot/grub $(ISO_DIR)/boot/apps
	cp $(BUILD)/kernel.elf $(ISO_DIR)/boot/kernel.elf
	cp boot/grub.cfg $(ISO_DIR)/boot/grub/grub.cfg
	cp $(GUI_APP_OUTPUTS) $(ISO_DIR)/boot/apps/
	grub-mkrescue -o $(BUILD)/os.iso $(ISO_DIR)

# -------------------------
# Disk
# -------------------------
BUILTIN_APP_OUTPUTS = \
$(BUILD)/APPS/BANK.APP \
$(BUILD)/APPS/EDITOR.APP \
$(BUILD)/APPS/IDE.APP

$(BUILD)/APPS:
	mkdir -p $@

$(BUILD)/APPS/BANK.APP: | $(BUILD)/APPS
	python3 -c "import struct,sys; out_path, app_id = sys.argv[1], sys.argv[2].encode('ascii'); payload = app_id.ljust(6, b'\0')[:6]; header = struct.pack('<IHHIII', 0x50524953, 1, 0, 0, len(payload), 0); f = open(out_path, 'wb'); f.write(header); f.write(payload); f.close()" "$@" "BANK"

$(BUILD)/APPS/EDITOR.APP: | $(BUILD)/APPS
	python3 -c "import struct,sys; out_path, app_id = sys.argv[1], sys.argv[2].encode('ascii'); payload = app_id.ljust(6, b'\0')[:6]; header = struct.pack('<IHHIII', 0x50524953, 1, 0, 0, len(payload), 0); f = open(out_path, 'wb'); f.write(header); f.write(payload); f.close()" "$@" "EDITOR"

$(BUILD)/APPS/IDE.APP: | $(BUILD)/APPS
	python3 -c "import struct,sys; out_path, app_id = sys.argv[1], sys.argv[2].encode('ascii'); payload = app_id.ljust(6, b'\0')[:6]; header = struct.pack('<IHHIII', 0x50524953, 1, 0, 0, len(payload), 0); f = open(out_path, 'wb'); f.write(header); f.write(payload); f.close()" "$@" "IDE"

$(BUILD)/disk.img: $(BUILTIN_APP_OUTPUTS) | $(GUI_APP_OUTPUTS)
	truncate -s 64M $@
	printf 'label: dos\nunit: sectors\n\nstart=2048, size=129024, type=c, bootable\n' | sfdisk $@
	mkfs.fat -F 32 -n PRISMOS --offset=2048 $@
	mmd -i $@@@1048576 ::/APPS
	mcopy -i $@@@1048576 $(BUILTIN_APP_OUTPUTS) ::/APPS/

$(BUILD)/disk-secondary.img:
	truncate -s 2G $@
	printf 'label: dos\nunit: sectors\n\nstart=2048, size=4192256, type=c, bootable\n' | sfdisk $@
	mkfs.fat -F 32 -n SECONDARY --offset=2048 $@

$(BUILD)/disk.vhdx: $(BUILD)/disk.img
	qemu-img convert -f raw -O vhdx $< $@

# -------------------------
# RUN (NO KVM)
# -------------------------
check-disk-unmounted:
	@if mount | awk -v target="$(DISK_MOUNT_POINT)" '$$3 == target { found = 1 } END { exit !found }' || \
		find "$(BUILD)" -type f -name '*.qemu-nbd-state' -print -quit 2>/dev/null | grep -q .; then \
		echo "Disk image is mounted on the host; run make unmount-disk first." >&2; \
		exit 1; \
	fi

run: QEMU_DISK_IMAGE=$(BUILD)/disk.vhdx
run: QEMU_DISK_FORMAT=vhdx
run: $(RUN_BUILD_TARGETS)
	$(QEMU) $(QEMU_FLAGS) -netdev user,id=net0 -device e1000,netdev=net0 -serial stdio

run-serial: check-disk-unmounted os.iso $(QEMU_DISK_IMAGE)
	$(QEMU) $(QEMU_FLAGS) -serial stdio

run-serial-log: QEMU_DISK_IMAGE=$(BUILD)/disk.vhdx
run-serial-log: QEMU_DISK_FORMAT=vhdx
run-serial-log: check-disk-unmounted os.iso $(BUILD)/disk.vhdx
	$(QEMU) $(QEMU_FLAGS) -netdev user,id=net0 -device e1000,netdev=net0 -serial file:$(BUILD)/serial.log

run-vhdx: QEMU_DISK_IMAGE=$(BUILD)/disk.vhdx
run-vhdx: QEMU_DISK_FORMAT=vhdx
run-vhdx: check-disk-unmounted os.iso $(BUILD)/disk.vhdx
	$(QEMU) $(QEMU_FLAGS)

run-secondary: QEMU_DISK_IMAGE=$(BUILD)/disk.vhdx
run-secondary: QEMU_DISK_FORMAT=vhdx
run-secondary: check-disk-unmounted os.iso $(BUILD)/disk.vhdx $(BUILD)/disk-secondary.img
	$(QEMU) $(QEMU_FLAGS) -drive file=$(BUILD)/disk-secondary.img,format=raw,if=ide,index=1,media=disk \
		-netdev user,id=net0 -device e1000,netdev=net0

run-net: check-disk-unmounted os.iso $(QEMU_DISK_IMAGE)
	$(QEMU) $(QEMU_FLAGS) -netdev user,id=net0 -device e1000,netdev=net0

run-net-serial: check-disk-unmounted os.iso $(QEMU_DISK_IMAGE)
	$(QEMU) $(QEMU_FLAGS) -netdev user,id=net0 -device e1000,netdev=net0 -serial stdio

run-ac97: check-disk-unmounted os.iso $(QEMU_DISK_IMAGE)
	$(QEMU) $(QEMU_FLAGS) -audiodev $(QEMU_AUDIO_BACKEND),id=audio0 -device AC97,audiodev=audio0

run-piano: check-disk-unmounted os.iso
	python3 tools/run-piano.py "$(QEMU)" "$(BUILD)/os.iso" "$(PIANO_DISK_IMAGE)" "$(QEMU_AUDIO_BACKEND)"

# -------------------------
# HOST IMAGE ACCESS
# -------------------------
mount-disk: $(QEMU_DISK_IMAGE)
	sudo bash tools/mount-disk-image.sh mount "$(QEMU_DISK_IMAGE)" "$(QEMU_DISK_FORMAT)" "$(DISK_MOUNT_POINT)" 1

unmount-disk:
	sudo bash tools/mount-disk-image.sh unmount "$(DISK_MOUNT_POINT)"

mount-vhdx: $(BUILD)/disk.vhdx
	sudo bash tools/mount-disk-image.sh mount "$(BUILD)/disk.vhdx" vhdx "$(DISK_MOUNT_POINT)" 1

unmount-vhdx:
	sudo bash tools/mount-disk-image.sh unmount "$(DISK_MOUNT_POINT)"

# -------------------------
# RUN (KVM - FAST)
# -------------------------
run-kvm: check-disk-unmounted os.iso $(QEMU_DISK_IMAGE)
	$(QEMU) $(QEMU_FLAGS) -enable-kvm -cpu host -m 512M

run-kvm-serial: check-disk-unmounted os.iso $(QEMU_DISK_IMAGE)
	$(QEMU) $(QEMU_FLAGS) -enable-kvm -cpu host -m 512M -serial stdio

# -------------------------
# Tools
# -------------------------
prismcc: tools/prismcc.c src/apps/app_format.h | $(BUILD)
	gcc -O2 -Wall -Wextra -Isrc $< -o $(BUILD)/prismcc

clean:
	@if mount | awk -v target="$(DISK_MOUNT_POINT)" '$$3 == target { found = 1 } END { exit !found }' || \
		find "$(BUILD)" -type f -name '*.qemu-nbd-state' -print -quit 2>/dev/null | grep -q .; then \
		echo "Disk image is mounted on the host; unmount it before make clean." >&2; \
		exit 1; \
	fi
	rm -rf $(BUILD)