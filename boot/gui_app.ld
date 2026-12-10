ENTRY(_start)
SECTIONS
{
    . = 0x40100000;
    .text : { KEEP(*(.entry)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0,
        "GUI applications must keep writable state on the stack or in the private data page")
}
