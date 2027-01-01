/* vxboot.h - the Violyx boot protocol: what Boot-Cat hands the kernel when it starts it.
 *
 * The kernel carries one request (vxb_request, in its section .vxboot): two magic numbers, the
 * version of the protocol it wants and a field for the answer. Boot-Cat finds the request in the
 * loaded kernel, fills one vxb_info and writes its address into the request before it jumps to
 * the kernel. Every address in vxb_info is one the kernel can use as it is (in the direct map of
 * physical memory, at hhdm), except rsdp and efi_st, which are physical, as the firmware gives
 * them.
 *
 * At the jump: 64-bit long mode, interrupts off, page tables with the direct map of all memory
 * at hhdm, the screen write-combining and the kernel at its link address; a stack of 64 KB;
 * the firmware's boot services ended. Used by kernel/main.c, kernel/efi.c and boot/bootcat.c.
 *
 * Copyright (c) 2026-2027, Merecete. BSD-3-Clause, see LICENSE. */
#ifndef VXBOOT_H
#define VXBOOT_H

#define VXB_MAGIC0 0x544f4f42584c4f56ull /* "VOLXBOOT" */
#define VXB_MAGIC1 0x8e1c5a37d04b29f6ull
#define VXB_VERSION 1

/* kinds of memory */
#define VXB_USABLE 0       /* free for the kernel */
#define VXB_RESERVED 1     /* the firmware's, never to be touched */
#define VXB_ACPI_RECLAIM 2 /* ACPI tables: free once they are read */
#define VXB_ACPI_NVS 3     /* ACPI, kept */
#define VXB_BAD 4          /* broken memory */
#define VXB_LOADER 5       /* Boot-Cat's: these answers, the page tables, the stack */
#define VXB_KERNEL 6       /* the kernel and its modules */
#define VXB_SCREEN 7       /* the frame buffer */

typedef struct {
    unsigned long long base, length, type;
} vxb_mem;

typedef struct {
    unsigned long long address, size; /* where it was loaded */
    char path[128];                   /* as boot.conf names it, for example /boot/violyx.elf */
} vxb_file;

#define VXB_MAXMOD 4

typedef struct {
    unsigned long long version, size; /* VXB_VERSION and sizeof(vxb_info) of Boot-Cat */
    unsigned long long hhdm;          /* the direct map of physical memory starts here */
    /* the screen: 32 bits a dot, the shift of each colour in a dot */
    unsigned long long fb, fb_width, fb_height, fb_pitch;
    unsigned int fb_bpp;
    unsigned char fb_red_shift, fb_green_shift, fb_blue_shift, fb_pad;
    unsigned long long rsdp;   /* ACPI, physical, 0 if none */
    unsigned long long efi_st; /* the EFI system table, physical */
    /* the EFI memory map as the firmware gave it at the end */
    unsigned long long efi_map, efi_map_size, efi_desc_size, efi_desc_version;
    /* the memory map: sorted, neighbours of one kind merged */
    unsigned long long mem_count, mem; /* mem: vxb_mem[mem_count] */
    /* where the kernel came from */
    vxb_file kernel;
    unsigned int optical;         /* 1: from a CD or DVD (the live system) */
    unsigned int partition_index; /* the partition, counted from 1; 0 unknown */
    unsigned int mbr_disk_id;     /* the disk ID of an MBR disk, 0 if none */
    unsigned int pad;
    unsigned char gpt_disk_guid[16], gpt_part_guid[16]; /* zeros if not GPT */
    /* the modules of boot.conf (the installer image) */
    unsigned long long module_count;
    vxb_file modules[VXB_MAXMOD];
} vxb_info;

typedef struct {
    unsigned long long magic[2]; /* VXB_MAGIC0, VXB_MAGIC1 */
    unsigned long long version;  /* the version the kernel wants */
    unsigned long long info;     /* Boot-Cat's answer: the address of a vxb_info, 0 if none */
} vxb_request;

#endif
