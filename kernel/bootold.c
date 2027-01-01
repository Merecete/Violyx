/* bootold.c - the start by the Boot-Cat of Violyx 0.5.1 and older.
 *
 * Up to 0.5.1 Boot-Cat handed the kernel its information in the form of the Limine boot
 * protocol: requests in the kernel, each with an ID, and answers in Boot-Cat's own layout. After
 * an update from such a version, the first start of the new kernel still comes from that old
 * Boot-Cat (the update brings only the kernel; the kernel then puts its own Boot-Cat in place,
 * kernel/update.c). So for this one start the kernel also carries those requests and reads the
 * answers into a vxb_info, as the Boot-Cat of today would give it.
 *
 * Only what the old Boot-Cat wrote is read; the numbers are those it looks for. This file can go
 * once no update from 0.5.1 or older is offered any more.
 *
 * Copyright (c) 2026-2027, Merecete. BSD-3-Clause, see LICENSE. */
#include "os.h"
#include "vxboot.h"

#define OLD __attribute__((used, section(".vxboot"))) static volatile
#define ID(a, b) {0xc7b1dd30df4c8b88ull, 0x0a82e883a194f07bull, a, b}
typedef struct {
    u64 id[4], revision, response;
} oreq;
OLD u64 obase[3] = {0xf9562b2d5c95a6c8ull, 0x6a7b384944536bdcull, 3};
OLD oreq o_fb = {ID(0x9d5827dcd881dd75ull, 0xa3148604f6fab11bull), 0, 0};
OLD oreq o_mem = {ID(0x67cf3d9d378a806full, 0xe304acdfc50c3c62ull), 0, 0};
OLD oreq o_hhdm = {ID(0x48dcf1cb8ad2b852ull, 0x63984e959a98244bull), 0, 0};
OLD oreq o_rsdp = {ID(0xc5e77b6b397e7b43ull, 0x27637845accdcf3cull), 0, 0};
OLD oreq o_kfile = {ID(0xad97e90e83f1ed67ull, 0x31eb5d1c5ff23b69ull), 0, 0};
OLD oreq o_mod = {ID(0x3e7e279702be32afull, 0xca1c4f3bd1280ceeull), 0, 0};
OLD oreq o_est = {ID(0x5ceba5163eaaf6d6ull, 0x0a6981610cf65fccull), 0, 0};
OLD oreq o_emap = {ID(0x7df62a431d6872d5ull, 0xa4fcdfb3e57306c8ull), 0, 0};

/* the answers as the old Boot-Cat laid them out */
typedef struct {
    u64 revision, address, size, path, cmdline;
    u32 media, unused, tftp_ip, tftp_port, partition_index, mbr_disk_id;
    u8 disk_guid[16], part_guid[16], uuid[16];
} ofile;
typedef struct {
    u64 address, width, height, pitch;
    u16 bpp;
    u8 model, red_size, red_shift, green_size, green_shift, blue_size, blue_shift;
} ofb;

static void ofile_to(const ofile *f, vxb_file *t) {
    t->address = f->address;
    t->size = f->size;
    const char *p = f->path ? (const char *)f->path : "";
    strlcpy_(t->path, p, sizeof t->path);
}
/* 1 if the old Boot-Cat answered; o then holds what it said */
int boot_old(vxb_info *o) {
    if (!o_fb.response || !o_mem.response || !o_hhdm.response)
        return 0;
    memset(o, 0, sizeof *o);
    o->version = VXB_VERSION;
    o->size = sizeof *o;
    o->hhdm = ((const u64 *)o_hhdm.response)[1];
    const u64 *fr = (const u64 *)o_fb.response; /* revision, count, list */
    if (!fr[1])
        return 0;
    const ofb *f = *(const ofb *const *)fr[2];
    o->fb = f->address;
    o->fb_width = f->width;
    o->fb_height = f->height;
    o->fb_pitch = f->pitch;
    o->fb_bpp = f->bpp;
    o->fb_red_shift = f->red_shift;
    o->fb_green_shift = f->green_shift;
    o->fb_blue_shift = f->blue_shift;
    /* the memory map: a list of pointers to entries of the same layout as vxb_mem */
    static vxb_mem mem[256];
    const u64 *mr = (const u64 *)o_mem.response; /* revision, count, list */
    const vxb_mem *const *ml = (const vxb_mem *const *)mr[2];
    u64 n = mr[1] < 256 ? mr[1] : 256;
    for (u64 i = 0; i < n; i++)
        mem[i] = *ml[i];
    o->mem_count = n;
    o->mem = (u64)mem;
    if (o_rsdp.response)
        o->rsdp = ((const u64 *)o_rsdp.response)[1];
    if (o_est.response)
        o->efi_st = ((const u64 *)o_est.response)[1];
    if (o_emap.response) {
        const u64 *e = (const u64 *)o_emap.response; /* revision, map, size, desc size, version */
        o->efi_map = e[1];
        o->efi_map_size = e[2];
        o->efi_desc_size = e[3];
        o->efi_desc_version = e[4];
    }
    if (o_kfile.response) {
        const ofile *k = *(const ofile *const *)((const u64 *)o_kfile.response + 1);
        if (k) {
            ofile_to(k, &o->kernel);
            o->optical = k->media == 1;
            o->partition_index = k->partition_index;
            o->mbr_disk_id = k->mbr_disk_id;
            memcpy(o->gpt_disk_guid, k->disk_guid, 16);
            memcpy(o->gpt_part_guid, k->part_guid, 16);
        }
    }
    if (o_mod.response) {
        const u64 *m = (const u64 *)o_mod.response; /* revision, count, list */
        const ofile *const *list = (const ofile *const *)m[2];
        for (u64 i = 0; i < m[1] && i < VXB_MAXMOD; i++)
            ofile_to(list[i], &o->modules[o->module_count++]);
    }
    return 1;
}
