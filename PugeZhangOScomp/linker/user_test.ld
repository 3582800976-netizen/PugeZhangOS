/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
OUTPUT_ARCH(riscv)
ENTRY(main)

PHDRS
{
    code   PT_LOAD FLAGS(5); /* read + execute */
    rodata PT_LOAD FLAGS(4); /* read */
    data   PT_LOAD FLAGS(6); /* read + write */
}

SECTIONS
{
    . = 0x1000;
    .text : {
        *(.text.entry)
        *(.text .text.*)
    } :code

    . = ALIGN(0x1000);
    .rodata : {
        *(.srodata .srodata.*)
        *(.rodata .rodata.*)
    } :rodata

    . = ALIGN(0x1000);
    .data : {
        *(.sdata .sdata.*)
        *(.data .data.*)
        *(.got .got.*)
    } :data
    .bss ALIGN(16) : {
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /DISCARD/ : {
        *(.eh_frame .eh_frame.* .eh_frame_hdr)
        *(.note .note.*)
    }
}
