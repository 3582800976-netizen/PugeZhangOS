/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
    .section .data.ramdisk,"aw",@progbits
    .balign 16
    .global ram_disk_image_start, ram_disk_image_end
ram_disk_image_start:
    .incbin RAM_DISK_IMAGE
ram_disk_image_end:
