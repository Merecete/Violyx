/* The parts of UEFI that Boot-Cat uses, written down from the UEFI specification.
 *
 * Copyright (c) 2026-2027, Merecete
 * SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef uint64_t u64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef int64_t i64;
typedef u64 status;
typedef void *handle;
#define API __attribute__((ms_abi))
#define EFI_OK 0
#define EFI_ERR(s) ((i64)(s) < 0)
#define EFI_BUFFER_TOO_SMALL (0x8000000000000005ull)

typedef struct {
    u32 a;
    u16 b, c;
    u8 d[8];
} guid;

typedef struct {
    u64 sig;
    u32 rev, size, crc, res;
} table_hdr;

typedef struct {
    u16 scan, ch;
} key_in;
typedef struct text_in {
    status API (*reset)(struct text_in *, u8);
    status API (*read)(struct text_in *, key_in *);
    void *wait;
} text_in;
typedef struct text_out {
    status API (*reset)(struct text_out *, u8);
    status API (*out)(struct text_out *, const u16 *);
    void *test, *query, *setmode, *attr;
    status API (*clear)(struct text_out *);
    void *pos;
    status API (*cursor)(struct text_out *, u8);
    void *mode;
} text_out;

typedef struct {
    u32 type, pad;
    u64 phys, virt, pages, attr;
} mem_desc;

typedef struct {
    table_hdr hdr;
    void *raise_tpl, *restore_tpl;
    status API (*alloc_pages)(u32 kind, u32 mtype, u64 pages, u64 *addr);
    status API (*free_pages)(u64 addr, u64 pages);
    status API (*get_memory_map)(u64 *size, mem_desc *map, u64 *key, u64 *dsize, u32 *dver);
    status API (*alloc_pool)(u32 mtype, u64 size, void **buf);
    status API (*free_pool)(void *buf);
    void *create_event, *set_timer, *wait_event, *signal_event, *close_event, *check_event;
    void *install_proto, *reinstall_proto, *uninstall_proto;
    status API (*handle_proto)(handle h, const guid *g, void **iface);
    void *reserved, *register_notify, *locate_handle;
    status API (*locate_device_path)(const guid *g, void **path, handle *h);
    void *install_config;
    status API (*load_image)(u8 policy, handle parent, void *path, void *src, u64 size, handle *img);
    status API (*start_image)(handle img, u64 *exit_size, u16 **exit_data);
    void *exit, *unload_image;
    status API (*exit_boot_services)(handle image, u64 key);
    void *next_count;
    status API (*stall)(u64 us);
    status API (*set_watchdog)(u64 timeout, u64 code, u64 size, const u16 *data);
    void *connect, *disconnect, *open_proto, *close_proto, *open_proto_info;
    void *protos_per_handle;
    status API (*locate_handle_buffer)(u32 search, const guid *g, void *key, u64 *n, handle **buf);
    status API (*locate_proto)(const guid *g, void *reg, void **iface);
} boot_services;

typedef struct {
    guid g;
    void *table;
} config_table;

typedef struct {
    table_hdr hdr;
    void *get_time, *set_time, *get_wakeup, *set_wakeup, *set_virtual_map, *convert_pointer;
    status API (*get_var)(const u16 *name, const guid *vendor, u32 *attr, u64 *size, void *data);
    void *next_var_name;
    status API (*set_var)(const u16 *name, const guid *vendor, u32 attr, u64 size, const void *data);
    void *next_high_count;
    void API (*reset_system)(u32 type, status st, u64 size, void *data); /* 0 restart, 2 off */
} runtime_services;

typedef struct {
    table_hdr hdr;
    u16 *vendor;
    u32 fw_rev, pad;
    handle con_in_h;
    text_in *con_in;
    handle con_out_h;
    text_out *con_out;
    handle err_h;
    text_out *err;
    runtime_services *rt;
    boot_services *bs;
    u64 ntables;
    config_table *tables;
} system_table;

typedef struct {
    u32 rev, pad;
    handle parent;
    system_table *st;
    handle device;
    void *file_path;
    void *reserved;
    u32 opt_size, pad2;
    void *opts;
    void *base;
    u64 size;
    u32 code_type, data_type;
    void *unload;
} loaded_image;

typedef struct file {
    u64 rev;
    status API (*open)(struct file *, struct file **, const u16 *, u64 mode, u64 attr);
    status API (*close)(struct file *);
    void *del;
    status API (*read)(struct file *, u64 *size, void *buf);
    void *write, *getpos, *setpos;
    status API (*info)(struct file *, const guid *, u64 *size, void *buf);
} file;
typedef struct fs {
    u64 rev;
    status API (*open_volume)(struct fs *, file **root);
} fs;

typedef struct {
    u32 media_id;
    u8 removable, present, logical, ro, wcache, pad[3];
    u32 block_size, io_align, pad2;
    u64 last_block;
} block_media;
typedef struct block_io {
    u64 rev;
    block_media *media;
    void *reset;
    status API (*read)(struct block_io *, u32 media, u64 lba, u64 size, void *buf);
} block_io;

typedef struct {
    u8 type, sub;
    u16 len;
} dev_path;

typedef struct {
    u32 ver, w, h, format;
    u32 rmask, gmask, bmask, xmask;
    u32 scan;
} gop_info;
typedef struct {
    u32 max, mode;
    gop_info *info;
    u64 info_size, fb, fb_size;
} gop_mode;
typedef struct gop {
    status API (*query)(struct gop *, u32 mode, u64 *size, gop_info **info);
    status API (*set)(struct gop *, u32 mode);
    void *blt;
    gop_mode *mode;
} gop;

typedef struct {
    u32 size, pad;
    u8 *edid;
} edid_active;

static const guid G_LOADED_IMAGE = {0x5B1B31A1, 0x9562, 0x11d2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static const guid G_FS = {0x964E5B22, 0x6459, 0x11d2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static const guid G_FILE_INFO = {0x09576E92, 0x6D3F, 0x11d2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static const guid G_BLOCK_IO = {0x964E5B21, 0x6459, 0x11d2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static const guid G_DEVICE_PATH = {0x09576E91, 0x6D3F, 0x11d2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static const guid G_GOP = {0x9042A9DE, 0x23DC, 0x4A38, {0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A}};
static const guid G_EDID = {0xBD8C1056, 0x9F36, 0x44EC, {0x92, 0xA8, 0xA6, 0x33, 0x7F, 0x81, 0x79, 0x86}};
static const guid G_GLOBAL = {0x8BE4DF61, 0x93CA, 0x11d2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}};
/* Boot-Cat's own variables: the system started last */
static const guid G_BOOTCAT = {0x6B0C47A7, 0x0B0C, 0x4A7E, {0x9C, 0x41, 0x56, 0x49, 0x4F, 0x4C, 0x59, 0x58}};
static const guid G_ACPI20 = {0x8868E871, 0xE4F1, 0x11D3, {0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81}};
static const guid G_ACPI10 = {0xEB9D2D30, 0x2D88, 0x11D3, {0x9A, 0x16, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D}};

enum { ANY_PAGES = 0, MAX_ADDRESS = 1 };
enum {
    M_RESERVED, M_LOADER_CODE, M_LOADER_DATA, M_BS_CODE, M_BS_DATA, M_RT_CODE, M_RT_DATA,
    M_CONVENTIONAL, M_UNUSABLE, M_ACPI_RECLAIM, M_ACPI_NVS, M_MMIO, M_MMIO_PORT, M_PAL, M_PERSISTENT
};
