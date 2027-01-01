/* vxmp3.h: an MPEG audio decoder: Layer I, II and III (MP3), MPEG-1, MPEG-2 and MPEG 2.5,
 * mono and stereo (also joint stereo with mid/side and intensity).
 *
 *   vxm_dec d; vxm_init(&d);
 *   int n = vxm_decode(&d, data, bytes, pcm, &info);
 *
 * n: samples per channel of the frame (0: none, e.g. a damaged frame or the start of a stream
 * after a jump); pcm (up to VXM_MAX_SAMPLES shorts) gets them interleaved; info.frame_bytes:
 * how many bytes to go on (junk before the frame included); 0 when the data ends in the middle
 * of a frame. pcm may be NULL to only walk the frames.
 *
 * Written for Violyx. The tables at the start are data of the standard ISO/IEC 11172-3
 * (synthesis window, Huffman codes); everything is computed in float.
 * Header only; needs <math.h>.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#ifndef VXMP3_H
#define VXMP3_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define VXM_MAX_SAMPLES (1152 * 2)

/* ---- data of ISO/IEC 11172-3 (the standard's tables, not code) */
/* the synthesis window, D[i] * 65536 for i = 0..256; D[512 - i] = -D[i] (i not a multiple of
   64), D[512 - i] = D[i] (a multiple of 64) */
static const int32_t vxm_dwin[257] = {
    0, -1, -1, -1, -1, -1, -1, -2, -2, -2, -2, -3,
    -3, -4, -4, -5, -5, -6, -7, -7, -8, -9, -10, -11,
    -13, -14, -16, -17, -19, -21, -24, -26, -29, -31, -35, -38,
    -41, -45, -49, -53, -58, -63, -68, -73, -79, -85, -91, -97,
    -104, -111, -117, -125, -132, -139, -147, -154, -161, -169, -176, -183,
    -190, -196, -202, -208, 213, 218, 222, 225, 227, 228, 228, 227,
    224, 221, 215, 208, 200, 189, 177, 163, 146, 127, 106, 83,
    57, 29, -2, -36, -72, -111, -153, -197, -244, -294, -347, -401,
    -459, -519, -581, -645, -711, -779, -848, -919, -991, -1064, -1137, -1210,
    -1283, -1356, -1428, -1498, -1567, -1634, -1698, -1759, -1817, -1870, -1919, -1962,
    -2001, -2032, -2057, -2075, -2085, -2087, -2080, -2063, 2037, 2000, 1952, 1893,
    1822, 1739, 1644, 1535, 1414, 1280, 1131, 970, 794, 605, 402, 185,
    -45, -288, -545, -814, -1095, -1388, -1692, -2006, -2330, -2663, -3004, -3351,
    -3705, -4063, -4425, -4788, -5153, -5517, -5879, -6237, -6589, -6935, -7271, -7597,
    -7910, -8209, -8491, -8755, -8998, -9219, -9416, -9585, -9727, -9838, -9916, -9959,
    -9966, -9935, -9863, -9750, -9592, -9389, -9139, -8840, -8492, -8092, -7640, -7134,
    6574, 5959, 5288, 4561, 3776, 2935, 2037, 1082, 70, -998, -2122, -3300,
    -4533, -5818, -7154, -8540, -9975, -11455, -12980, -14548, -16155, -17799, -19478, -21189,
    -22929, -24694, -26482, -28289, -30112, -31947, -33791, -35640, -37489, -39336, -41176, -43006,
    -44821, -46617, -48390, -50137, -51853, -53534, -55178, -56778, -58333, -59838, -61289, -62684,
    -64019, -65290, -66494, -67629, -68692, -69679, -70590, -71420, -72169, -72835, -73415, -73908,
    -74313, -74630, -74856, -74992, 75038,
};
/* the Huffman codes of the big values: for each code table its size n (x and y run from 0
   to n - 1), then length and code of each pair (x, y), x * n + y in order */
static const uint8_t vxm_hlen[1378] = {
    1,3,2,3,1,3,6,3,3,5,5,5,6,2,2,6,3,2,5,5,5,6,1,3,
    6,7,3,3,6,7,6,6,7,8,7,6,7,8,3,3,5,7,3,2,4,5,4,4,
    5,6,6,5,6,7,1,3,6,8,8,9,3,4,6,7,7,8,6,5,7,8,8,9,
    7,7,8,9,9,9,7,7,8,9,9,10,8,8,9,10,10,10,2,3,6,8,8,9,
    3,2,4,8,8,8,6,4,6,8,8,9,8,8,8,9,9,10,8,7,8,9,10,10,
    9,8,9,9,11,11,3,3,5,6,8,9,3,3,4,5,6,8,4,4,5,6,7,8,
    6,5,6,7,7,8,7,6,7,7,8,9,8,7,8,8,9,9,1,3,6,8,9,9,
    9,10,3,4,6,7,8,9,8,8,6,6,7,8,9,10,9,9,7,7,8,9,10,10,
    9,10,8,8,9,10,10,10,10,10,9,9,10,10,11,11,10,11,8,8,9,10,10,10,
    11,11,9,8,9,10,10,11,11,11,2,3,5,7,8,9,8,9,3,3,4,6,8,8,
    7,8,5,5,6,7,8,9,8,8,7,6,7,9,8,10,8,9,8,8,8,9,9,10,
    9,10,8,8,9,10,10,11,10,11,8,7,7,8,9,10,10,10,8,7,8,9,10,10,
    10,10,4,3,5,7,8,9,9,9,3,3,4,5,7,7,8,8,5,4,5,6,7,8,
    7,8,6,5,6,6,7,8,8,8,7,6,7,7,8,8,8,9,8,7,8,8,8,9,
    8,9,8,7,7,8,8,9,9,10,9,8,8,9,9,9,9,10,1,4,6,7,8,9,
    9,10,9,10,11,11,12,12,13,13,3,4,6,7,8,8,9,9,9,9,10,10,11,12,
    12,12,6,6,7,8,9,9,10,10,9,10,10,11,11,12,13,13,7,7,8,9,9,10,
    10,10,10,11,11,11,11,12,13,13,8,7,9,9,10,10,11,11,10,11,11,12,12,13,
    13,14,9,8,9,10,10,10,11,11,11,11,12,11,13,13,14,14,9,9,10,10,11,11,
    11,11,11,12,12,12,13,13,14,14,10,9,10,11,11,11,12,12,12,12,13,13,13,14,
    16,16,9,8,9,10,10,11,11,12,12,12,12,13,13,14,15,15,10,9,10,10,11,11,
    11,13,12,13,13,14,14,14,16,15,10,10,10,11,11,12,12,13,12,13,14,13,14,15,
    16,17,11,10,10,11,12,12,12,12,13,13,13,14,15,15,15,16,11,11,11,12,12,13,
    12,13,14,14,15,15,15,16,16,16,12,11,12,13,13,13,14,14,14,14,14,15,16,15,
    16,16,13,12,12,13,13,13,15,14,14,17,15,15,15,17,16,16,12,12,13,14,14,14,
    15,14,15,15,16,16,19,18,19,16,3,4,5,7,7,8,9,9,9,10,10,11,11,11,
    12,13,4,3,5,6,7,7,8,8,8,9,9,10,10,10,11,11,5,5,5,6,7,7,
    8,8,8,9,9,10,10,11,11,11,6,6,6,7,7,8,8,9,9,9,10,10,10,11,
    11,11,7,6,7,7,8,8,9,9,9,9,10,10,10,11,11,11,8,7,7,8,8,8,
    9,9,9,9,10,10,11,11,11,12,9,7,8,8,8,9,9,9,9,10,10,10,11,11,
    12,12,9,8,8,9,9,9,9,10,10,10,10,10,11,11,11,12,9,8,8,9,9,9,
    9,10,10,10,10,11,11,12,12,12,9,8,9,9,9,9,10,10,10,11,11,11,11,12,
    12,12,10,9,9,9,10,10,10,10,10,11,11,11,11,12,13,12,10,9,9,9,10,10,
    10,10,11,11,11,11,12,12,12,13,11,10,9,10,10,10,11,11,11,11,11,11,12,12,
    13,13,11,10,10,10,10,11,11,11,11,12,12,12,12,12,13,13,12,11,11,11,11,11,
    11,11,12,12,12,12,13,13,12,13,12,11,11,11,11,11,11,12,12,12,12,12,13,13,
    13,13,1,4,6,8,9,9,10,10,11,11,11,12,12,12,13,9,3,4,6,7,8,9,
    9,9,10,10,10,11,12,11,12,8,6,6,7,8,9,9,10,10,11,10,11,11,11,12,
    12,9,8,7,8,9,9,10,10,10,11,11,12,12,12,13,13,10,9,8,9,9,10,10,
    11,11,11,12,12,12,13,13,13,9,9,8,9,9,10,11,11,12,11,12,12,13,13,13,
    14,10,10,9,9,10,11,11,11,11,12,12,12,12,13,13,14,10,10,9,10,10,11,11,
    11,12,12,13,13,13,13,15,15,10,10,10,10,11,11,11,12,12,13,13,13,13,14,14,
    14,10,11,10,10,11,11,12,12,13,13,13,13,14,13,14,13,11,11,11,10,11,12,12,
    12,12,13,14,14,14,15,15,14,10,12,11,11,11,12,12,13,14,14,14,14,14,14,13,
    14,11,12,12,12,12,12,13,13,13,13,15,14,14,14,14,16,11,14,12,12,12,13,13,
    14,14,14,16,15,15,15,17,15,11,13,13,11,12,14,14,13,14,14,15,16,15,17,15,
    14,11,9,8,8,9,9,10,10,10,11,11,11,11,11,11,11,8,4,4,6,7,8,9,
    9,10,10,11,11,11,11,11,12,9,4,4,5,6,7,8,8,9,9,9,10,10,10,10,
    10,8,6,5,6,7,7,8,8,9,9,9,9,10,10,10,11,7,7,6,7,7,8,8,
    8,9,9,9,9,10,10,10,10,7,8,7,7,8,8,8,8,9,9,9,10,10,10,10,
    11,7,9,7,8,8,8,8,9,9,9,9,10,10,10,10,10,7,9,8,8,8,8,9,
    9,9,9,10,10,10,10,10,11,7,10,8,8,8,9,9,9,9,10,10,10,10,10,11,
    11,8,10,9,9,9,9,9,9,9,9,10,10,10,10,11,11,8,10,9,9,9,9,9,
    9,10,10,10,10,10,11,11,11,8,11,9,9,9,9,10,10,10,10,10,10,11,11,11,
    11,8,11,10,9,9,9,10,10,10,10,10,10,11,11,11,11,8,11,10,10,10,10,10,
    10,10,10,10,11,11,11,11,11,8,11,10,10,10,10,10,10,10,11,11,11,11,11,11,
    11,8,12,10,10,10,10,10,10,11,11,11,11,11,11,11,11,8,8,7,7,7,7,7,
    7,7,7,7,7,8,8,8,8,4,
};
static const uint32_t vxm_hcode[1378] = {
    0x1, 0x1, 0x1, 0x0, 0x1, 0x2, 0x1, 0x3, 0x1, 0x1, 0x3, 0x2,
    0x0, 0x3, 0x2, 0x1, 0x1, 0x1, 0x1, 0x3, 0x2, 0x0, 0x1, 0x2,
    0x6, 0x5, 0x3, 0x1, 0x4, 0x4, 0x7, 0x5, 0x7, 0x1, 0x6, 0x1,
    0x1, 0x0, 0x7, 0x3, 0x5, 0x1, 0x6, 0x2, 0x3, 0x2, 0x5, 0x4,
    0x4, 0x1, 0x3, 0x3, 0x2, 0x0, 0x1, 0x2, 0xa, 0x13, 0x10, 0xa,
    0x3, 0x3, 0x7, 0xa, 0x5, 0x3, 0xb, 0x4, 0xd, 0x11, 0x8, 0x4,
    0xc, 0xb, 0x12, 0xf, 0xb, 0x2, 0x7, 0x6, 0x9, 0xe, 0x3, 0x1,
    0x6, 0x4, 0x5, 0x3, 0x2, 0x0, 0x3, 0x4, 0x6, 0x12, 0xc, 0x5,
    0x5, 0x1, 0x2, 0x10, 0x9, 0x3, 0x7, 0x3, 0x5, 0xe, 0x7, 0x3,
    0x13, 0x11, 0xf, 0xd, 0xa, 0x4, 0xd, 0x5, 0x8, 0xb, 0x5, 0x1,
    0xc, 0x4, 0x4, 0x1, 0x1, 0x0, 0x7, 0x5, 0x9, 0xe, 0xf, 0x7,
    0x6, 0x4, 0x5, 0x5, 0x6, 0x7, 0x7, 0x6, 0x8, 0x8, 0x8, 0x5,
    0xf, 0x6, 0x9, 0xa, 0x5, 0x1, 0xb, 0x7, 0x9, 0x6, 0x4, 0x1,
    0xe, 0x4, 0x6, 0x2, 0x6, 0x0, 0x1, 0x2, 0xa, 0x17, 0x23, 0x1e,
    0xc, 0x11, 0x3, 0x3, 0x8, 0xc, 0x12, 0x15, 0xc, 0x7, 0xb, 0x9,
    0xf, 0x15, 0x20, 0x28, 0x13, 0x6, 0xe, 0xd, 0x16, 0x22, 0x2e, 0x17,
    0x12, 0x7, 0x14, 0x13, 0x21, 0x2f, 0x1b, 0x16, 0x9, 0x3, 0x1f, 0x16,
    0x29, 0x1a, 0x15, 0x14, 0x5, 0x3, 0xe, 0xd, 0xa, 0xb, 0x10, 0x6,
    0x5, 0x1, 0x9, 0x8, 0x7, 0x8, 0x4, 0x4, 0x2, 0x0, 0x3, 0x4,
    0xa, 0x18, 0x22, 0x21, 0x15, 0xf, 0x5, 0x3, 0x4, 0xa, 0x20, 0x11,
    0xb, 0xa, 0xb, 0x7, 0xd, 0x12, 0x1e, 0x1f, 0x14, 0x5, 0x19, 0xb,
    0x13, 0x3b, 0x1b, 0x12, 0xc, 0x5, 0x23, 0x21, 0x1f, 0x3a, 0x1e, 0x10,
    0x7, 0x5, 0x1c, 0x1a, 0x20, 0x13, 0x11, 0xf, 0x8, 0xe, 0xe, 0xc,
    0x9, 0xd, 0xe, 0x9, 0x4, 0x1, 0xb, 0x4, 0x6, 0x6, 0x6, 0x3,
    0x2, 0x0, 0x9, 0x6, 0x10, 0x21, 0x29, 0x27, 0x26, 0x1a, 0x7, 0x5,
    0x6, 0x9, 0x17, 0x10, 0x1a, 0xb, 0x11, 0x7, 0xb, 0xe, 0x15, 0x1e,
    0xa, 0x7, 0x11, 0xa, 0xf, 0xc, 0x12, 0x1c, 0xe, 0x5, 0x20, 0xd,
    0x16, 0x13, 0x12, 0x10, 0x9, 0x5, 0x28, 0x11, 0x1f, 0x1d, 0x11, 0xd,
    0x4, 0x2, 0x1b, 0xc, 0xb, 0xf, 0xa, 0x7, 0x4, 0x1, 0x1b, 0xc,
    0x8, 0xc, 0x6, 0x3, 0x1, 0x0, 0x1, 0x5, 0xe, 0x15, 0x22, 0x33,
    0x2e, 0x47, 0x2a, 0x34, 0x44, 0x34, 0x43, 0x2c, 0x2b, 0x13, 0x3, 0x4,
    0xc, 0x13, 0x1f, 0x1a, 0x2c, 0x21, 0x1f, 0x18, 0x20, 0x18, 0x1f, 0x23,
    0x16, 0xe, 0xf, 0xd, 0x17, 0x24, 0x3b, 0x31, 0x4d, 0x41, 0x1d, 0x28,
    0x1e, 0x28, 0x1b, 0x21, 0x2a, 0x10, 0x16, 0x14, 0x25, 0x3d, 0x38, 0x4f,
    0x49, 0x40, 0x2b, 0x4c, 0x38, 0x25, 0x1a, 0x1f, 0x19, 0xe, 0x23, 0x10,
    0x3c, 0x39, 0x61, 0x4b, 0x72, 0x5b, 0x36, 0x49, 0x37, 0x29, 0x30, 0x35,
    0x17, 0x18, 0x3a, 0x1b, 0x32, 0x60, 0x4c, 0x46, 0x5d, 0x54, 0x4d, 0x3a,
    0x4f, 0x1d, 0x4a, 0x31, 0x29, 0x11, 0x2f, 0x2d, 0x4e, 0x4a, 0x73, 0x5e,
    0x5a, 0x4f, 0x45, 0x53, 0x47, 0x32, 0x3b, 0x26, 0x24, 0xf, 0x48, 0x22,
    0x38, 0x5f, 0x5c, 0x55, 0x5b, 0x5a, 0x56, 0x49, 0x4d, 0x41, 0x33, 0x2c,
    0x2b, 0x2a, 0x2b, 0x14, 0x1e, 0x2c, 0x37, 0x4e, 0x48, 0x57, 0x4e, 0x3d,
    0x2e, 0x36, 0x25, 0x1e, 0x14, 0x10, 0x35, 0x19, 0x29, 0x25, 0x2c, 0x3b,
    0x36, 0x51, 0x42, 0x4c, 0x39, 0x36, 0x25, 0x12, 0x27, 0xb, 0x23, 0x21,
    0x1f, 0x39, 0x2a, 0x52, 0x48, 0x50, 0x2f, 0x3a, 0x37, 0x15, 0x16, 0x1a,
    0x26, 0x16, 0x35, 0x19, 0x17, 0x26, 0x46, 0x3c, 0x33, 0x24, 0x37, 0x1a,
    0x22, 0x17, 0x1b, 0xe, 0x9, 0x7, 0x22, 0x20, 0x1c, 0x27, 0x31, 0x4b,
    0x1e, 0x34, 0x30, 0x28, 0x34, 0x1c, 0x12, 0x11, 0x9, 0x5, 0x2d, 0x15,
    0x22, 0x40, 0x38, 0x32, 0x31, 0x2d, 0x1f, 0x13, 0xc, 0xf, 0xa, 0x7,
    0x6, 0x3, 0x30, 0x17, 0x14, 0x27, 0x24, 0x23, 0x35, 0x15, 0x10, 0x17,
    0xd, 0xa, 0x6, 0x1, 0x4, 0x2, 0x10, 0xf, 0x11, 0x1b, 0x19, 0x14,
    0x1d, 0xb, 0x11, 0xc, 0x10, 0x8, 0x1, 0x1, 0x0, 0x1, 0x7, 0xc,
    0x12, 0x35, 0x2f, 0x4c, 0x7c, 0x6c, 0x59, 0x7b, 0x6c, 0x77, 0x6b, 0x51,
    0x7a, 0x3f, 0xd, 0x5, 0x10, 0x1b, 0x2e, 0x24, 0x3d, 0x33, 0x2a, 0x46,
    0x34, 0x53, 0x41, 0x29, 0x3b, 0x24, 0x13, 0x11, 0xf, 0x18, 0x29, 0x22,
    0x3b, 0x30, 0x28, 0x40, 0x32, 0x4e, 0x3e, 0x50, 0x38, 0x21, 0x1d, 0x1c,
    0x19, 0x2b, 0x27, 0x3f, 0x37, 0x5d, 0x4c, 0x3b, 0x5d, 0x48, 0x36, 0x4b,
    0x32, 0x1d, 0x34, 0x16, 0x2a, 0x28, 0x43, 0x39, 0x5f, 0x4f, 0x48, 0x39,
    0x59, 0x45, 0x31, 0x42, 0x2e, 0x1b, 0x4d, 0x25, 0x23, 0x42, 0x3a, 0x34,
    0x5b, 0x4a, 0x3e, 0x30, 0x4f, 0x3f, 0x5a, 0x3e, 0x28, 0x26, 0x7d, 0x20,
    0x3c, 0x38, 0x32, 0x5c, 0x4e, 0x41, 0x37, 0x57, 0x47, 0x33, 0x49, 0x33,
    0x46, 0x1e, 0x6d, 0x35, 0x31, 0x5e, 0x58, 0x4b, 0x42, 0x7a, 0x5b, 0x49,
    0x38, 0x2a, 0x40, 0x2c, 0x15, 0x19, 0x5a, 0x2b, 0x29, 0x4d, 0x49, 0x3f,
    0x38, 0x5c, 0x4d, 0x42, 0x2f, 0x43, 0x30, 0x35, 0x24, 0x14, 0x47, 0x22,
    0x43, 0x3c, 0x3a, 0x31, 0x58, 0x4c, 0x43, 0x6a, 0x47, 0x36, 0x26, 0x27,
    0x17, 0xf, 0x6d, 0x35, 0x33, 0x2f, 0x5a, 0x52, 0x3a, 0x39, 0x30, 0x48,
    0x39, 0x29, 0x17, 0x1b, 0x3e, 0x9, 0x56, 0x2a, 0x28, 0x25, 0x46, 0x40,
    0x34, 0x2b, 0x46, 0x37, 0x2a, 0x19, 0x1d, 0x12, 0xb, 0xb, 0x76, 0x44,
    0x1e, 0x37, 0x32, 0x2e, 0x4a, 0x41, 0x31, 0x27, 0x18, 0x10, 0x16, 0xd,
    0xe, 0x7, 0x5b, 0x2c, 0x27, 0x26, 0x22, 0x3f, 0x34, 0x2d, 0x1f, 0x34,
    0x1c, 0x13, 0xe, 0x8, 0x9, 0x3, 0x7b, 0x3c, 0x3a, 0x35, 0x2f, 0x2b,
    0x20, 0x16, 0x25, 0x18, 0x11, 0xc, 0xf, 0xa, 0x2, 0x1, 0x47, 0x25,
    0x22, 0x1e, 0x1c, 0x14, 0x11, 0x1a, 0x15, 0x10, 0xa, 0x6, 0x8, 0x6,
    0x2, 0x0, 0x1, 0x5, 0xe, 0x2c, 0x4a, 0x3f, 0x6e, 0x5d, 0xac, 0x95,
    0x8a, 0xf2, 0xe1, 0xc3, 0x178, 0x11, 0x3, 0x4, 0xc, 0x14, 0x23, 0x3e,
    0x35, 0x2f, 0x53, 0x4b, 0x44, 0x77, 0xc9, 0x6b, 0xcf, 0x9, 0xf, 0xd,
    0x17, 0x26, 0x43, 0x3a, 0x67, 0x5a, 0xa1, 0x48, 0x7f, 0x75, 0x6e, 0xd1,
    0xce, 0x10, 0x2d, 0x15, 0x27, 0x45, 0x40, 0x72, 0x63, 0x57, 0x9e, 0x8c,
    0xfc, 0xd4, 0xc7, 0x183, 0x16d, 0x1a, 0x4b, 0x24, 0x44, 0x41, 0x73, 0x65,
    0xb3, 0xa4, 0x9b, 0x108, 0xf6, 0xe2, 0x18b, 0x17e, 0x16a, 0x9, 0x42, 0x1e,
    0x3b, 0x38, 0x66, 0xb9, 0xad, 0x109, 0x8e, 0xfd, 0xe8, 0x190, 0x184, 0x17a,
    0x1bd, 0x10, 0x6f, 0x36, 0x34, 0x64, 0xb8, 0xb2, 0xa0, 0x85, 0x101, 0xf4,
    0xe4, 0xd9, 0x181, 0x16e, 0x2cb, 0xa, 0x62, 0x30, 0x5b, 0x58, 0xa5, 0x9d,
    0x94, 0x105, 0xf8, 0x197, 0x18d, 0x174, 0x17c, 0x379, 0x374, 0x8, 0x55, 0x54,
    0x51, 0x9f, 0x9c, 0x8f, 0x104, 0xf9, 0x1ab, 0x191, 0x188, 0x17f, 0x2d7, 0x2c9,
    0x2c4, 0x7, 0x9a, 0x4c, 0x49, 0x8d, 0x83, 0x100, 0xf5, 0x1aa, 0x196, 0x18a,
    0x180, 0x2df, 0x167, 0x2c6, 0x160, 0xb, 0x8b, 0x81, 0x43, 0x7d, 0xf7, 0xe9,
    0xe5, 0xdb, 0x189, 0x2e7, 0x2e1, 0x2d0, 0x375, 0x372, 0x1b7, 0x4, 0xf3, 0x78,
    0x76, 0x73, 0xe3, 0xdf, 0x18c, 0x2ea, 0x2e6, 0x2e0, 0x2d1, 0x2c8, 0x2c2, 0xdf,
    0x1b4, 0x6, 0xca, 0xe0, 0xde, 0xda, 0xd8, 0x185, 0x182, 0x17d, 0x16c, 0x378,
    0x1bb, 0x2c3, 0x1b8, 0x1b5, 0x6c0, 0x4, 0x2eb, 0xd3, 0xd2, 0xd0, 0x172, 0x17b,
    0x2de, 0x2d3, 0x2ca, 0x6c7, 0x373, 0x36d, 0x36c, 0xd83, 0x361, 0x2, 0x179, 0x171,
    0x66, 0xbb, 0x2d6, 0x2d2, 0x166, 0x2c7, 0x2c5, 0x362, 0x6c6, 0x367, 0xd82, 0x366,
    0x1b2, 0x0, 0xc, 0xa, 0x7, 0xb, 0xa, 0x11, 0xb, 0x9, 0xd, 0xc,
    0xa, 0x7, 0x5, 0x3, 0x1, 0x3, 0xf, 0xd, 0x2e, 0x50, 0x92, 0x106,
    0xf8, 0x1b2, 0x1aa, 0x29d, 0x28d, 0x289, 0x26d, 0x205, 0x408, 0x58, 0xe, 0xc,
    0x15, 0x26, 0x47, 0x82, 0x7a, 0xd8, 0xd1, 0xc6, 0x147, 0x159, 0x13f, 0x129,
    0x117, 0x2a, 0x2f, 0x16, 0x29, 0x4a, 0x44, 0x80, 0x78, 0xdd, 0xcf, 0xc2,
    0xb6, 0x154, 0x13b, 0x127, 0x21d, 0x12, 0x51, 0x27, 0x4b, 0x46, 0x86, 0x7d,
    0x74, 0xdc, 0xcc, 0xbe, 0xb2, 0x145, 0x137, 0x125, 0x10f, 0x10, 0x93, 0x48,
    0x45, 0x87, 0x7f, 0x76, 0x70, 0xd2, 0xc8, 0xbc, 0x160, 0x143, 0x132, 0x11d,
    0x21c, 0xe, 0x107, 0x42, 0x81, 0x7e, 0x77, 0x72, 0xd6, 0xca, 0xc0, 0xb4,
    0x155, 0x13d, 0x12d, 0x119, 0x106, 0xc, 0xf9, 0x7b, 0x79, 0x75, 0x71, 0xd7,
    0xce, 0xc3, 0xb9, 0x15b, 0x14a, 0x134, 0x123, 0x110, 0x208, 0xa, 0x1b3, 0x73,
    0x6f, 0x6d, 0xd3, 0xcb, 0xc4, 0xbb, 0x161, 0x14c, 0x139, 0x12a, 0x11b, 0x213,
    0x17d, 0x11, 0x1ab, 0xd4, 0xd0, 0xcd, 0xc9, 0xc1, 0xba, 0xb1, 0xa9, 0x140,
    0x12f, 0x11e, 0x10c, 0x202, 0x179, 0x10, 0x14f, 0xc7, 0xc5, 0xbf, 0xbd, 0xb5,
    0xae, 0x14d, 0x141, 0x131, 0x121, 0x113, 0x209, 0x17b, 0x173, 0xb, 0x29c, 0xb8,
    0xb7, 0xb3, 0xaf, 0x158, 0x14b, 0x13a, 0x130, 0x122, 0x115, 0x212, 0x17f, 0x175,
    0x16e, 0xa, 0x28c, 0x15a, 0xab, 0xa8, 0xa4, 0x13e, 0x135, 0x12b, 0x11f, 0x114,
    0x107, 0x201, 0x177, 0x170, 0x16a, 0x6, 0x288, 0x142, 0x13c, 0x138, 0x133, 0x12e,
    0x124, 0x11c, 0x10d, 0x105, 0x200, 0x178, 0x172, 0x16c, 0x167, 0x4, 0x26c, 0x12c,
    0x128, 0x126, 0x120, 0x11a, 0x111, 0x10a, 0x203, 0x17c, 0x176, 0x171, 0x16d, 0x169,
    0x165, 0x2, 0x409, 0x118, 0x116, 0x112, 0x10b, 0x108, 0x103, 0x17e, 0x17a, 0x174,
    0x16f, 0x16b, 0x168, 0x166, 0x164, 0x0, 0x2b, 0x14, 0x13, 0x11, 0xf, 0xd,
    0xb, 0x9, 0x7, 0x6, 0x4, 0x7, 0x5, 0x3, 0x1, 0x3,
};
/* table number -> first entry, size, linbits (0 and 4, 14: no table) */
static const uint16_t vxm_htab[32][3] = {
    {0, 0, 0}, {0, 2, 0}, {4, 3, 0}, {13, 3, 0},
    {0, 0, 0}, {22, 4, 0}, {38, 4, 0}, {54, 6, 0},
    {90, 6, 0}, {126, 6, 0}, {162, 8, 0}, {226, 8, 0},
    {290, 8, 0}, {354, 16, 0}, {0, 0, 0}, {610, 16, 0},
    {866, 16, 1}, {866, 16, 2}, {866, 16, 3}, {866, 16, 4},
    {866, 16, 6}, {866, 16, 8}, {866, 16, 10}, {866, 16, 13},
    {1122, 16, 4}, {1122, 16, 5}, {1122, 16, 6}, {1122, 16, 7},
    {1122, 16, 8}, {1122, 16, 9}, {1122, 16, 11}, {1122, 16, 13},
};
/* count1 table A: length and code of v w x y (v the highest bit of the index); table B is
   the four bits inverted */
static const uint8_t vxm_c1len[16] = {1, 4, 4, 5, 4, 6, 5, 6, 4, 5, 5, 6, 5, 6, 6, 6};
static const uint8_t vxm_c1code[16] = {1, 5, 4, 5, 6, 5, 4, 4, 7, 3, 6, 0, 7, 2, 3, 1};

/* ---- frame headers */

#define VXM_HDR_OK(h)                                                                         \
    ((h)[0] == 0xff && (((h)[1] & 0xf0) == 0xf0 || ((h)[1] & 0xfe) == 0xe2) &&                  \
     ((h)[1] & 6) != 0 && ((h)[2] >> 4) != 15 && (((h)[2] >> 2) & 3) != 3)

static int vxm_mpeg1(const uint8_t *h) {
    return (h[1] & 8) != 0;
}
static int vxm_layer(const uint8_t *h) {
    return 4 - ((h[1] >> 1) & 3);
}
static int vxm_hz(const uint8_t *h) {
    static const int r[3] = {44100, 48000, 32000};
    int hz = r[(h[2] >> 2) & 3];
    if (!vxm_mpeg1(h))
        hz >>= 1;
    if (!(h[1] & 0x10))
        hz >>= 1; /* MPEG 2.5 */
    return hz;
}
static int vxm_kbps(const uint8_t *h) {
    static const uint16_t br[2][3][15] = {
        {{0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
         {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
         {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256}},
        {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
         {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
         {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448}}};
    return br[vxm_mpeg1(h)][vxm_layer(h) - 1 == 0 ? 2 : vxm_layer(h) == 2 ? 1 : 0][h[2] >> 4];
}
static int vxm_samples(const uint8_t *h) {
    int l = vxm_layer(h);
    return l == 1 ? 384 : l == 2 || vxm_mpeg1(h) ? 1152 : 576;
}
static int vxm_padding(const uint8_t *h) {
    return (h[2] & 2) ? (vxm_layer(h) == 1 ? 4 : 1) : 0;
}
/* bytes without padding; free format uses the measured size */
static int vxm_fbytes(const uint8_t *h, int free_bytes) {
    int k = vxm_kbps(h);
    if (!k)
        return free_bytes;
    int n = vxm_samples(h) * k * 125 / vxm_hz(h);
    if (vxm_layer(h) == 1)
        n &= ~3;
    return n;
}
/* the same stream: same version, layer, rate, and both free or both not */
static int vxm_same(const uint8_t *a, const uint8_t *b) {
    return VXM_HDR_OK(b) && !((a[1] ^ b[1]) & 0xfe) && !((a[2] ^ b[2]) & 0x0c) &&
           !(((a[2] & 0xf0) == 0) ^ ((b[2] & 0xf0) == 0));
}

/* ---- bits (MSB first) */

typedef struct {
    const uint8_t *p;
    int pos, limit; /* in bits */
} vxm_bits;

static uint32_t vxm_get(vxm_bits *b, int n) {
    uint32_t v = 0;
    while (n > 0) {
        int byte = b->pos >> 3, sh = b->pos & 7, take = 8 - sh;
        if (take > n)
            take = n;
        uint32_t x = b->pos < b->limit ? b->p[byte] : 0;
        x = (x >> (8 - sh - take)) & ((1u << take) - 1);
        v = v << take | x;
        b->pos += take;
        n -= take;
    }
    return v;
}
static int vxm_get1(vxm_bits *b) {
    int v = b->pos < b->limit ? (b->p[b->pos >> 3] >> (7 - (b->pos & 7))) & 1 : 0;
    b->pos++;
    return v;
}

/* ---- tables made at the start */

static float vxm_pow43[8207];
static float vxm_D[512];
static float vxm_N[64][32];
static float vxm_win[4][36];
static float vxm_cs[8], vxm_ca[8];
static float vxm_cos36[18][36], vxm_cos12[6][12];
static uint16_t vxm_tree[2900][2]; /* Huffman trees: inner nodes; 0x8000 | x << 4 | y leaves */
static uint16_t vxm_troot[16];
static int vxm_ready;

static void vxm_tables(void) {
    if (vxm_ready)
        return;
    for (int i = 0; i < 8207; i++)
        vxm_pow43[i] = (float)pow((double)i, 4.0 / 3.0);
    for (int i = 0; i <= 256; i++) {
        vxm_D[i] = (float)(vxm_dwin[i] / 65536.0);
        if (i && i < 256)
            vxm_D[512 - i] = (float)((i % 64 ? -vxm_dwin[i] : vxm_dwin[i]) / 65536.0);
    }
    for (int i = 0; i < 64; i++)
        for (int k = 0; k < 32; k++)
            vxm_N[i][k] = (float)cos((16 + i) * (2 * k + 1) * M_PI / 64);
    for (int i = 0; i < 36; i++) {
        vxm_win[0][i] = (float)sin(M_PI / 36 * (i + 0.5));
        vxm_win[1][i] = i < 18 ? vxm_win[0][i] : i < 24 ? 1.0f : i < 30 ? (float)sin(M_PI / 12 * (i - 18 + 0.5)) : 0.0f;
        vxm_win[3][i] = i < 6 ? 0.0f : i < 12 ? (float)sin(M_PI / 12 * (i - 6 + 0.5)) : i < 18 ? 1.0f : vxm_win[0][i];
        vxm_win[2][i] = i < 12 ? (float)sin(M_PI / 12 * (i + 0.5)) : 0.0f;
    }
    static const double ci[8] = {-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037};
    for (int i = 0; i < 8; i++) {
        double s = sqrt(1 + ci[i] * ci[i]);
        vxm_cs[i] = (float)(1 / s);
        vxm_ca[i] = (float)(ci[i] / s);
    }
    for (int k = 0; k < 18; k++)
        for (int i = 0; i < 36; i++)
            vxm_cos36[k][i] = (float)cos(M_PI / 72 * (2 * i + 1 + 18) * (2 * k + 1));
    for (int k = 0; k < 6; k++)
        for (int i = 0; i < 12; i++)
            vxm_cos12[k][i] = (float)cos(M_PI / 24 * (2 * i + 1 + 6) * (2 * k + 1));
    /* the code trees: node 0 is free, children 0 = none yet */
    int nodes = 1;
    for (int t = 0; t < 32; t++) {
        int off = vxm_htab[t][0], n = vxm_htab[t][1];
        if (!n || (t >= 16 && t != 16 && t != 24))
            continue;
        int slot = t < 16 ? t : t == 16 ? 14 : 4; /* 4 and 14 have no table of their own */
        int root = nodes++;
        vxm_tree[root][0] = vxm_tree[root][1] = 0;
        vxm_troot[slot] = (uint16_t)root;
        for (int s = 0; s < n * n; s++) {
            int len = vxm_hlen[off + s];
            uint32_t code = vxm_hcode[off + s];
            int at = root;
            for (int b = len - 1; b >= 0; b--) {
                int bit = (int)(code >> b) & 1;
                if (!b)
                    vxm_tree[at][bit] = (uint16_t)(0x8000 | (s / n) << 4 | (s % n));
                else {
                    if (!vxm_tree[at][bit]) {
                        vxm_tree[nodes][0] = vxm_tree[nodes][1] = 0;
                        vxm_tree[at][bit] = (uint16_t)nodes++;
                    }
                    at = vxm_tree[at][bit];
                }
            }
        }
    }
    vxm_ready = 1;
}
/* the tree of a table number */
static int vxm_root(int t) {
    return t < 16 ? vxm_troot[t] : t < 24 ? vxm_troot[14] : vxm_troot[4];
}

/* ---- the decoder */

#define VXM_RES 2400 /* bytes kept for the bit reservoir (511 needed, a whole frame for safety) */
typedef struct {
    uint8_t header[4]; /* the last frame; header[0] = 0: not in sync */
    int free_bytes;
    float over[2][32][18];  /* Layer III: the second halves of the last blocks */
    float V[2][1024];
    int voff;
    uint8_t res[VXM_RES];
    int nres;
} vxm_dec;

typedef struct {
    int frame_bytes, frame_offset, channels, hz, layer, bitrate_kbps;
} vxm_info;

static void vxm_init(vxm_dec *d) {
    d->header[0] = 0;
}
static void vxm_reset(vxm_dec *d) {
    memset(d, 0, sizeof *d);
}

/* 32 subband samples of a channel through the polyphase filter: 32 samples out */
static void vxm_synth(vxm_dec *d, int ch, const float *s, float *out) {
    float *V = d->V[ch];
    /* the newest 64 values in front: voff is where they start (it moves back 64 a slot) */
    int o = d->voff;
    float v[64];
    /* V[32 - i] = -V[i] and V[48 + i] = V[48 - i]: 33 sums are enough */
    for (int i = 0; i < 64; i++) {
        if (i > 16 && i < 48)
            continue;
        float sum = 0;
        const float *n = vxm_N[i];
        for (int k = 0; k < 32; k++)
            sum += n[k] * s[k];
        v[i] = sum;
    }
    for (int i = 17; i <= 32; i++)
        v[i] = -v[32 - i];
    for (int i = 33; i < 48; i++)
        v[i] = v[96 - i];
    for (int i = 0; i < 64; i++)
        V[(o + i) & 1023] = v[i];
    for (int j = 0; j < 32; j++) {
        float sum = 0;
        for (int i = 0; i < 8; i++) {
            sum += vxm_D[64 * i + j] * V[(o + 128 * i + j) & 1023];
            sum += vxm_D[64 * i + 32 + j] * V[(o + 128 * i + 96 + j) & 1023];
        }
        out[j] = sum;
    }
}
static short vxm_s16(float f) {
    f *= 32768.0f;
    int x = (int)(f + (f >= 0 ? 0.5f : -0.5f));
    return (short)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
}
/* ns time slots of 32 subbands for nch channels (sb[ch][slot][32]) to pcm */
static void vxm_output(vxm_dec *d, float (*sb)[18][32], int ns, int nch, short *pcm) {
    float t[32];
    for (int s = 0; s < ns; s++) {
        for (int c = 0; c < nch; c++) {
            if (c == 0)
                d->voff = (d->voff + 1024 - 64) & 1023;
            vxm_synth(d, c, sb[c][s], t);
            for (int j = 0; j < 32; j++)
                pcm[(s * 32 + j) * nch + c] = vxm_s16(t[j]);
        }
    }
}

/* ---- Layer III */

static const uint8_t vxm_sfl[9][22] = {
    {4, 4, 4, 4, 4, 4, 6, 6, 8, 8, 10, 12, 16, 20, 24, 28, 34, 42, 50, 54, 76, 158},
    {4, 4, 4, 4, 4, 4, 6, 6, 6, 8, 10, 12, 16, 18, 22, 28, 34, 40, 46, 54, 54, 192},
    {4, 4, 4, 4, 4, 4, 6, 6, 8, 10, 12, 16, 20, 24, 30, 38, 46, 56, 68, 84, 102, 26},
    {6, 6, 6, 6, 6, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 38, 46, 52, 60, 68, 58, 54},
    {6, 6, 6, 6, 6, 6, 8, 10, 12, 14, 16, 18, 22, 26, 32, 38, 46, 54, 62, 70, 76, 36},
    {6, 6, 6, 6, 6, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 38, 46, 52, 60, 68, 58, 54},
    {6, 6, 6, 6, 6, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 38, 46, 52, 60, 68, 58, 54},
    {6, 6, 6, 6, 6, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 38, 46, 52, 60, 68, 58, 54},
    {12, 12, 12, 12, 12, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 76, 90, 2, 2, 2, 2, 2}};
static const uint8_t vxm_sfs[9][13] = {
    {4, 4, 4, 4, 6, 8, 10, 12, 14, 18, 22, 30, 56}, {4, 4, 4, 4, 6, 6, 10, 12, 14, 16, 20, 26, 66},
    {4, 4, 4, 4, 6, 8, 12, 16, 20, 26, 34, 42, 12}, {4, 4, 4, 6, 6, 8, 10, 14, 18, 26, 32, 42, 18},
    {4, 4, 4, 6, 8, 10, 12, 14, 18, 24, 32, 44, 12}, {4, 4, 4, 6, 8, 10, 12, 14, 18, 24, 30, 40, 18},
    {4, 4, 4, 6, 8, 10, 12, 14, 18, 24, 30, 40, 18}, {4, 4, 4, 6, 8, 10, 12, 14, 18, 24, 30, 40, 18},
    {8, 8, 8, 12, 16, 20, 24, 28, 36, 2, 2, 2, 26}};
static const uint8_t vxm_pretab[22] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                       1, 1, 1, 1, 2, 2, 3, 3, 3, 2, 0};
/* MPEG-2: scalefactors per part, [kind][long, short, mixed][part] */
static const uint8_t vxm_nsf[6][3][4] = {
    {{6, 5, 5, 5}, {9, 9, 9, 9}, {6, 9, 9, 9}},     {{6, 5, 7, 3}, {9, 9, 12, 6}, {6, 9, 12, 6}},
    {{11, 10, 0, 0}, {18, 18, 0, 0}, {15, 18, 0, 0}}, {{7, 7, 7, 0}, {12, 12, 12, 0}, {6, 15, 12, 0}},
    {{6, 6, 6, 3}, {12, 9, 9, 6}, {6, 12, 9, 6}},   {{8, 8, 5, 0}, {15, 12, 9, 0}, {6, 18, 9, 0}}};

typedef struct {
    int part23, big, gain, sfc, ws, btype, mixed, tsel[3], sbg[3], r0, r1, preflag, sfscale,
        c1tab;
    int scfsi;
} vxm_gr;

/* the bands of a granule in the order of the data: widths; long ones first, then the short
   ones window by window. Returns their number; *nlong the long ones */
static int vxm_bands(const vxm_gr *g, int sr, uint8_t *w, int *nlong) {
    int n = 0;
    if (!g->ws || g->btype != 2) {
        for (int i = 0; i < 22; i++)
            w[n++] = vxm_sfl[sr][i];
        *nlong = 22;
        return n;
    }
    int f = 0, i = 0;
    if (g->mixed) {
        while (f < 36) {
            w[n++] = vxm_sfl[sr][i];
            f += vxm_sfl[sr][i++];
        }
    }
    *nlong = n;
    /* short bands from frequency f / 3 on (0 or 12 per window) */
    int start = f / 3, at = 0;
    for (i = 0; i < 13; i++) {
        int b0 = at, b1 = at + vxm_sfs[sr][i];
        at = b1;
        if (b1 <= start)
            continue;
        int width = b1 - (b0 < start ? start : b0);
        for (int k = 0; k < 3; k++)
            w[n++] = (uint8_t)width;
    }
    return n;
}

static int vxm_huff(vxm_bits *b, int t, int *x, int *y) {
    int at = vxm_root(t);
    for (int k = 0; k < 24; k++) {
        int nx = vxm_tree[at][vxm_get1(b)];
        if (nx & 0x8000) {
            *x = (nx >> 4) & 15;
            *y = nx & 15;
            return 1;
        }
        if (!nx)
            return 0;
        at = nx;
    }
    return 0;
}

/* the Huffman part: values to q[576] */
static void vxm_values(vxm_bits *b, const vxm_gr *g, const uint8_t *w, int nb, int end, int *q) {
    int r1, r2;
    {
        int s = 0, i;
        for (i = 0; i < nb && i <= g->r0; i++)
            s += w[i];
        r1 = s;
        if (g->ws)
            r2 = 576;
        else {
            for (; i < nb && i <= g->r0 + g->r1 + 1; i++)
                s += w[i];
            r2 = s;
        }
    }
    int big = g->big * 2;
    if (big > 576)
        big = 576;
    int i = 0;
    for (; i < big; i += 2) {
        int t = g->tsel[i < r1 ? 0 : i < r2 ? 1 : 2], x = 0, y = 0;
        if (vxm_htab[t][1]) {
            if (!vxm_huff(b, t, &x, &y))
                break;
            int lb = vxm_htab[t][2];
            if (lb && x == 15)
                x += (int)vxm_get(b, lb);
            if (x && vxm_get1(b))
                x = -x;
            if (lb && y == 15)
                y += (int)vxm_get(b, lb);
            if (y && vxm_get1(b))
                y = -y;
        }
        q[i] = x;
        q[i + 1] = y;
    }
    for (; i < big; i++)
        q[i] = 0;
    /* count1: quadruples of -1, 0, 1 */
    while (i + 4 <= 576 && b->pos < end) {
        int v;
        if (g->c1tab)
            v = 15 - (int)vxm_get(b, 4);
        else {
            int code = 0, len = 0, found = -1;
            while (len < 6 && found < 0) {
                code = code << 1 | vxm_get1(b);
                len++;
                for (int k = 0; k < 16; k++)
                    if (vxm_c1len[k] == len && vxm_c1code[k] == code) {
                        found = k;
                        break;
                    }
            }
            if (found < 0)
                break;
            v = found;
        }
        int val[4];
        for (int k = 0; k < 4; k++) {
            val[k] = (v >> (3 - k)) & 1;
            if (val[k] && vxm_get1(b))
                val[k] = -1;
        }
        if (b->pos > end) /* ran over: that quadruple does not count */
            break;
        for (int k = 0; k < 4; k++)
            q[i + k] = val[k];
        i += 4;
    }
    for (; i < 576; i++)
        q[i] = 0;
    b->pos = end;
}

/* scalefactors of one granule and channel to sf[] (in band order); mx[] the largest value
   each could have (for the intensity positions of MPEG-2) */
static void vxm_scalefactors(vxm_bits *b, const uint8_t *h, vxm_gr *g, int gr, int ch, int nb,
                             int nlong, uint8_t *sf, uint8_t *mx, const uint8_t *sf0) {
    memset(sf, 0, 64);
    memset(mx, 0, 64);
    if (vxm_mpeg1(h)) {
        static const uint8_t s1[16] = {0, 0, 0, 0, 3, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4};
        static const uint8_t s2[16] = {0, 1, 2, 3, 0, 1, 2, 3, 1, 2, 3, 1, 2, 3, 2, 3};
        int l1 = s1[g->sfc], l2 = s2[g->sfc];
        if (g->ws && g->btype == 2) {
            /* long part (mixed: bands 0..7), then short bands window by window */
            int e = 0;
            for (; e < nlong; e++)
                sf[e] = (uint8_t)vxm_get(b, l1);
            int nshort = (nb - nlong) / 3; /* short bands from 0 or 3 */
            int first = g->mixed ? 3 : 0;
            for (int k = 0; k < nshort; k++) {
                int band = first + k;
                int l = band < 6 ? l1 : l2;
                for (int wi = 0; wi < 3; wi++, e++)
                    sf[e] = band < 12 ? (uint8_t)vxm_get(b, l) : 0;
            }
        } else {
            static const int grp[5] = {0, 6, 11, 16, 21};
            for (int k = 0; k < 4; k++) {
                int l = k < 2 ? l1 : l2;
                for (int e = grp[k]; e < grp[k + 1]; e++)
                    if (gr && (g->scfsi >> (3 - k) & 1))
                        sf[e] = sf0[e];
                    else
                        sf[e] = (uint8_t)vxm_get(b, l);
            }
        }
        return;
    }
    /* MPEG-2 */
    int is = (h[3] & 0x10) && ch == 1 && (h[3] >> 6) == 1;
    int sfc = g->sfc, kind, sl[4];
    g->preflag = 0;
    if (!is) {
        if (sfc < 400) {
            sl[0] = (sfc >> 4) / 5;
            sl[1] = (sfc >> 4) % 5;
            sl[2] = (sfc & 15) >> 2;
            sl[3] = sfc & 3;
            kind = 0;
        } else if (sfc < 500) {
            sfc -= 400;
            sl[0] = (sfc >> 2) / 5;
            sl[1] = (sfc >> 2) % 5;
            sl[2] = sfc & 3;
            sl[3] = 0;
            kind = 1;
        } else {
            sfc -= 500;
            sl[0] = sfc / 3;
            sl[1] = sfc % 3;
            sl[2] = sl[3] = 0;
            kind = 2;
            g->preflag = 1;
        }
    } else {
        sfc >>= 1;
        if (sfc < 180) {
            sl[0] = sfc / 36;
            sl[1] = (sfc % 36) / 6;
            sl[2] = sfc % 6;
            sl[3] = 0;
            kind = 3;
        } else if (sfc < 244) {
            sfc -= 180;
            sl[0] = (sfc & 63) >> 4;
            sl[1] = (sfc & 15) >> 2;
            sl[2] = sfc & 3;
            sl[3] = 0;
            kind = 4;
        } else {
            sfc -= 244;
            sl[0] = sfc / 3;
            sl[1] = sfc % 3;
            sl[2] = sl[3] = 0;
            kind = 5;
        }
    }
    int col = g->ws && g->btype == 2 ? (g->mixed ? 2 : 1) : 0, e = 0;
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < vxm_nsf[kind][col][k] && e < 64; i++, e++) {
            sf[e] = (uint8_t)vxm_get(b, sl[k]);
            mx[e] = (uint8_t)((1 << sl[k]) - 1);
        }
}

/* the requantized lines of a granule and channel */
static void vxm_requant(const vxm_gr *g, const uint8_t *w, int nb, int nlong, const uint8_t *sf,
                        const int *q, float *xr) {
    int i = 0, mul = g->sfscale ? 4 : 2;
    for (int e = 0; e < nb && i < 576; e++) {
        int qe; /* exponent in quarters */
        if (e < nlong) {
            int pre = g->preflag && e < 22 ? vxm_pretab[e] : 0;
            qe = g->gain - 210 - (sf[e] + pre) * mul;
        } else {
            int win = (e - nlong) % 3;
            qe = g->gain - 210 - 8 * g->sbg[win] - sf[e] * mul;
        }
        float f = (float)ldexp(1.0, qe >> 2);
        static const float frac[4] = {1.0f, 1.18920712f, 1.41421356f, 1.68179283f};
        f *= frac[qe & 3];
        for (int k = 0; k < w[e] && i < 576; k++, i++) {
            int v = q[i];
            if (!v)
                xr[i] = 0;
            else {
                int a = v < 0 ? -v : v;
                float m = a < 8207 ? vxm_pow43[a] : (float)pow((double)a, 4.0 / 3.0);
                xr[i] = v < 0 ? -m * f : m * f;
            }
        }
    }
    for (; i < 576; i++)
        xr[i] = 0;
}

/* joint stereo on both channels (lines in band order) */
static void vxm_stereo(const uint8_t *h, const vxm_gr *gr, const uint8_t *w, int nb, int nlong,
                       const uint8_t *sfr, const uint8_t *mxr, float *l, float *r) {
    int ms = (h[3] >> 6) == 1 && (h[3] & 0x20), is = (h[3] >> 6) == 1 && (h[3] & 0x10);
    const float s2 = 0.70710678f;
    if (!is) {
        if (ms)
            for (int i = 0; i < 576; i++) {
                float a = l[i], c = r[i];
                l[i] = (a + c) * s2;
                r[i] = (a - c) * s2;
            }
        return;
    }
    /* the last band of the right channel with sound, per window (one for all if there are
       long bands) */
    int start[64], top[3] = {-1, -1, -1}, f = 0;
    for (int e = 0; e < nb; e++) {
        start[e] = f;
        int lim = f + w[e] > 576 ? 576 : f + w[e];
        for (int i = f; i < lim; i++)
            if (r[i] != 0) {
                top[e % 3] = e;
                break;
            }
        f += w[e];
    }
    if (nlong) {
        int m = top[0] > top[1] ? top[0] : top[1];
        m = m > top[2] ? m : top[2];
        top[0] = top[1] = top[2] = m;
    }
    int mpeg1 = vxm_mpeg1(h);
    /* the positions; the last band of each window has none of its own */
    int pos[64], legal[64];
    for (int e = 0; e < nb; e++) {
        pos[e] = sfr[e];
        legal[e] = mpeg1 ? sfr[e] < 7 : sfr[e] != mxr[e];
    }
    int mb = nb > nlong ? 3 : 1;
    for (int i = 0; i < mb; i++) {
        int it = nb - mb + i, prev = it - mb;
        if (prev < 0)
            continue;
        if (top[i] >= prev) {
            pos[it] = mpeg1 ? 3 : 0;
            legal[it] = 1;
        } else {
            pos[it] = pos[prev];
            legal[it] = legal[prev];
        }
    }
    float io = (gr->sfc & 1) ? 0.70710678f : 0.84089642f;
    for (int e = 0; e < nb; e++) {
        int a = start[e], z = start[e] + w[e] > 576 ? 576 : start[e] + w[e];
        if (e <= top[e % 3] || !legal[e]) {
            if (ms)
                for (int i = a; i < z; i++) {
                    float x = l[i], c = r[i];
                    l[i] = (x + c) * s2;
                    r[i] = (x - c) * s2;
                }
            continue;
        }
        int ps = pos[e];
        float kl, kr;
        if (mpeg1) {
            /* tan(pos * pi / 12) = t: left t / (1 + t), right 1 / (1 + t) */
            static const float pan[7] = {0.0f, 0.21132487f, 0.36602540f, 0.5f,
                                         0.63397460f, 0.78867513f, 1.0f};
            kl = pan[ps];
            kr = 1 - pan[ps];
        } else if (!ps)
            kl = kr = 1;
        else if (ps & 1) {
            kl = (float)pow(io, (ps + 1) / 2);
            kr = 1;
        } else {
            kl = 1;
            kr = (float)pow(io, ps / 2);
        }
        for (int i = a; i < z; i++) {
            float x = l[i];
            l[i] = x * kl;
            r[i] = x * kr;
        }
    }
}

/* reordering, alias reduction, IMDCT, overlap: one granule of a channel to sb[18][32] */
static void vxm_hybrid(vxm_dec *d, int ch, const vxm_gr *g, const uint8_t *w, int nb, int nlong,
                       const float *xr, float (*out)[32]) {
    float x[576];
    memcpy(x, xr, sizeof x);
    int shortb = g->ws && g->btype == 2;
    float xs[3][192];
    int lsb = 32; /* subbands with long blocks */
    if (shortb) {
        /* the short part into windows: xs[w][f] */
        int f = 0, e;
        for (e = 0; e < nlong; e++)
            f += w[e];
        int fs = f / 3; /* per window frequency where it starts */
        lsb = g->mixed ? 2 : 0;
        memset(xs, 0, sizeof xs);
        int i = f;
        for (; e + 2 < nb; e += 3) {
            int width = w[e];
            for (int k = 0; k < 3; k++)
                for (int j = 0; j < width; j++, i++)
                    if (fs + j < 192 && i < 576)
                        xs[k][fs + j] = x[i];
            fs += width;
        }
    }
    /* alias reduction between long subbands */
    int lim = shortb ? (g->mixed ? 2 : 0) : 32;
    for (int sb = 1; sb < lim; sb++)
        for (int i = 0; i < 8; i++) {
            float lo = x[18 * sb - 1 - i], up = x[18 * sb + i];
            x[18 * sb - 1 - i] = lo * vxm_cs[i] - up * vxm_ca[i];
            x[18 * sb + i] = up * vxm_cs[i] + lo * vxm_ca[i];
        }
    for (int sb = 0; sb < 32; sb++) {
        float z[36];
        float *ov = d->over[ch][sb];
        if (sb < lsb) {
            int bt = g->ws ? (g->btype == 2 ? 0 : g->btype) : 0;
            const float *X = x + 18 * sb;
            const float *win = vxm_win[bt];
            int nz = 0;
            for (int k = 0; k < 18; k++)
                if (X[k] != 0)
                    nz = 1;
            if (!nz)
                memset(z, 0, sizeof z);
            else {
                /* y[17 - i] = -y[i] and y[35 - i] = y[18 + i] */
                float y[36];
                for (int i = 0; i < 27; i++) {
                    if (i == 9)
                        i = 18;
                    float s = 0;
                    for (int k = 0; k < 18; k++)
                        s += X[k] * vxm_cos36[k][i];
                    y[i] = s;
                }
                for (int i = 0; i < 9; i++) {
                    y[17 - i] = -y[i];
                    y[35 - i] = y[18 + i];
                }
                for (int i = 0; i < 36; i++)
                    z[i] = y[i] * win[i];
            }
        } else {
            memset(z, 0, sizeof z);
            for (int k = 0; k < 3; k++) {
                const float *X = xs[k] + 6 * sb;
                for (int i = 0; i < 12; i++) {
                    float s = 0;
                    for (int j = 0; j < 6; j++)
                        s += X[j] * vxm_cos12[j][i];
                    z[6 + 6 * k + i] += s * vxm_win[2][i];
                }
            }
        }
        for (int t = 0; t < 18; t++) {
            float v = z[t] + ov[t];
            ov[t] = z[18 + t];
            if ((sb & 1) && (t & 1))
                v = -v;
            out[t][sb] = v;
        }
    }
}

static int vxm_sr(const uint8_t *h) {
    int s = (h[2] >> 2) & 3;
    if (vxm_mpeg1(h))
        return s;
    if (h[1] & 0x10)
        return 3 + s;
    return 6 + s;
}

/* a whole Layer III frame; 0 if the bit reservoir does not reach back far enough */
static int vxm_layer3(vxm_dec *d, const uint8_t *h, const uint8_t *f, int fsize, short *pcm) {
    int nch = (h[3] >> 6) == 3 ? 1 : 2, mpeg1 = vxm_mpeg1(h), ngr = mpeg1 ? 2 : 1;
    vxm_bits b = {f, 32, fsize * 8};
    if (!(h[1] & 1))
        b.pos += 16;
    vxm_gr gi[2][2];
    memset(gi, 0, sizeof gi);
    int mdb = (int)vxm_get(&b, mpeg1 ? 9 : 8);
    b.pos += mpeg1 ? (nch == 1 ? 5 : 3) : (nch == 1 ? 1 : 2);
    int scfsi[2] = {0, 0};
    if (mpeg1)
        for (int c = 0; c < nch; c++)
            scfsi[c] = (int)vxm_get(&b, 4);
    for (int gr = 0; gr < ngr; gr++)
        for (int c = 0; c < nch; c++) {
            vxm_gr *g = &gi[gr][c];
            g->scfsi = scfsi[c];
            g->part23 = (int)vxm_get(&b, 12);
            g->big = (int)vxm_get(&b, 9);
            g->gain = (int)vxm_get(&b, 8);
            g->sfc = (int)vxm_get(&b, mpeg1 ? 4 : 9);
            g->ws = vxm_get1(&b);
            if (g->ws) {
                g->btype = (int)vxm_get(&b, 2);
                g->mixed = vxm_get1(&b);
                g->tsel[0] = (int)vxm_get(&b, 5);
                g->tsel[1] = (int)vxm_get(&b, 5);
                for (int k = 0; k < 3; k++)
                    g->sbg[k] = (int)vxm_get(&b, 3);
                g->r0 = g->btype == 2 && !g->mixed ? 8 : 7;
                g->r1 = 255;
                if (!g->btype)
                    return -1; /* not allowed */
            } else {
                for (int k = 0; k < 3; k++)
                    g->tsel[k] = (int)vxm_get(&b, 5);
                g->r0 = (int)vxm_get(&b, 4);
                g->r1 = (int)vxm_get(&b, 3);
            }
            if (mpeg1)
                g->preflag = vxm_get1(&b);
            g->sfscale = vxm_get1(&b);
            g->c1tab = vxm_get1(&b);
        }
    if (b.pos > b.limit)
        return -1;
    /* main data: the end of the reservoir, then the rest of this frame */
    int side = b.pos / 8, mlen = fsize - side;
    if (mlen < 0)
        mlen = 0;
    uint8_t buf[VXM_RES + 2900];
    int ok = d->nres >= mdb && mlen <= 2900;
    int blen = 0;
    if (ok) {
        memcpy(buf, d->res + d->nres - mdb, (size_t)mdb);
        memcpy(buf + mdb, f + side, (size_t)mlen);
        blen = mdb + mlen;
    }
    /* keep the end for the next frames */
    if (mlen > 0) {
        if (mlen >= VXM_RES) {
            memcpy(d->res, f + fsize - VXM_RES, VXM_RES);
            d->nres = VXM_RES;
        } else {
            if (d->nres + mlen > VXM_RES) {
                int drop = d->nres + mlen - VXM_RES;
                memmove(d->res, d->res + drop, (size_t)(d->nres - drop));
                d->nres -= drop;
            }
            memcpy(d->res + d->nres, f + side, (size_t)mlen);
            d->nres += mlen;
        }
    }
    if (!ok)
        return 0;
    vxm_bits m = {buf, 0, blen * 8};
    int sr = vxm_sr(h);
    static float xr[2][576];
    static int q[576];
    static float sbuf[2][18][32];
    uint8_t sf[2][64], mx[2][64], sf0[2][64];
    memset(sf0, 0, sizeof sf0);
    for (int gr = 0; gr < ngr; gr++) {
        uint8_t w[2][64];
        int nb[2], nl[2];
        for (int c = 0; c < nch; c++) {
            vxm_gr *g = &gi[gr][c];
            nb[c] = vxm_bands(g, sr, w[c], &nl[c]);
            int start = m.pos;
            vxm_scalefactors(&m, h, g, gr, c, nb[c], nl[c], sf[c], mx[c], sf0[c]);
            memcpy(sf0[c], sf[c], 64);
            int end = start + g->part23;
            if (end > m.limit)
                end = m.limit;
            if (m.pos > end)
                m.pos = end;
            vxm_values(&m, g, w[c], nb[c], end, q);
            vxm_requant(g, w[c], nb[c], nl[c], sf[c], q, xr[c]);
        }
        if (nch == 2 && (h[3] >> 6) == 1) {
            /* both channels must have the same blocks for joint stereo */
            if (gi[gr][0].ws == gi[gr][1].ws && gi[gr][0].btype == gi[gr][1].btype &&
                gi[gr][0].mixed == gi[gr][1].mixed)
                vxm_stereo(h, &gi[gr][1], w[1], nb[1], nl[1], sf[1], mx[1], xr[0], xr[1]);
        }
        for (int c = 0; c < nch; c++)
            vxm_hybrid(d, c, &gi[gr][c], w[c], nb[c], nl[c], xr[c], sbuf[c]);
        vxm_output(d, sbuf, 18, nch, pcm + gr * 576 * nch);
    }
    return 1;
}

/* ---- Layers I and II */

/* the number of levels per allocation code: classes of Layer II tables */
static const uint16_t vxm_lv[7][16] = {
    {0, 3, 7, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767, 65535},
    {0, 3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 65535},
    {0, 3, 5, 7, 9, 15, 31, 65535},
    {0, 3, 5, 65535},
    {0, 3, 5, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767},
    {0, 3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383},
    {0}};
typedef struct {
    uint8_t bits, cls, count; /* allocation bits, level class, subbands */
} vxm_l2band;

static int vxm_layer12(vxm_dec *d, const uint8_t *h, const uint8_t *f, int fsize, short *pcm) {
    int layer = vxm_layer(h), nch = (h[3] >> 6) == 3 ? 1 : 2;
    int mode = h[3] >> 6, ext = (h[3] >> 4) & 3;
    vxm_bits b = {f, 32, fsize * 8};
    if (!(h[1] & 1))
        b.pos += 16;
    int sblimit, bound;
    vxm_l2band parts[4];
    int nparts = 0;
    if (layer == 1) {
        sblimit = 32;
        bound = mode == 1 ? 4 + ext * 4 : 32;
    } else {
        bound = mode == 1 ? 4 + ext * 4 : 32;
        if (!vxm_mpeg1(h)) {
            parts[0] = (vxm_l2band){4, 5, 4};
            parts[1] = (vxm_l2band){3, 4, 7};
            parts[2] = (vxm_l2band){2, 4, 19};
            nparts = 3;
            sblimit = 30;
        } else {
            int kbps = vxm_kbps(h), hz = vxm_hz(h), per = kbps / nch;
            if (!kbps)
                per = 1000; /* free format: the high tables */
            if (per && per <= 48) {
                parts[0] = (vxm_l2band){4, 4, 2};
                parts[1] = (vxm_l2band){3, 4, hz == 32000 ? 10 : 6};
                nparts = 2;
                sblimit = hz == 32000 ? 12 : 8;
            } else {
                int big = hz != 48000 && per >= 96;
                parts[0] = (vxm_l2band){4, 0, 3};
                parts[1] = (vxm_l2band){4, 1, 8};
                parts[2] = (vxm_l2band){3, 2, 12};
                parts[3] = (vxm_l2band){2, 3, (uint8_t)(big ? 7 : 4)};
                nparts = 4;
                sblimit = big ? 30 : 27;
            }
        }
    }
    if (bound > sblimit)
        bound = sblimit;
    /* allocation: the number of levels per channel and subband (0: none) */
    int lev[2][32], cls[32];
    memset(lev, 0, sizeof lev);
    for (int sb = 0, p = 0, left = nparts ? parts[0].count : 0; sb < sblimit; sb++) {
        int nbits;
        if (layer == 1)
            nbits = 4;
        else {
            while (!left && p + 1 < nparts)
                left = parts[++p].count;
            left--;
            nbits = parts[p].bits;
            cls[sb] = parts[p].cls;
        }
        for (int c = 0; c < nch; c++) {
            if (c == 1 && sb >= bound) {
                lev[1][sb] = lev[0][sb];
                break;
            }
            int a = (int)vxm_get(&b, nbits);
            if (layer == 1)
                lev[c][sb] = a ? (a == 15 ? -1 : (1 << (a + 1)) - 1) : 0;
            else
                lev[c][sb] = vxm_lv[cls[sb]][a];
        }
    }
    for (int c = 0; c < nch; c++)
        for (int sb = 0; sb < sblimit; sb++)
            if (lev[c][sb] < 0)
                return -1;
    /* scalefactors: three per subband (one for Layer I) */
    int scfsi[2][32];
    float scf[2][32][3];
    if (layer == 2)
        for (int sb = 0; sb < sblimit; sb++)
            for (int c = 0; c < nch; c++)
                if (lev[c][sb])
                    scfsi[c][sb] = (int)vxm_get(&b, 2);
    for (int sb = 0; sb < sblimit; sb++)
        for (int c = 0; c < nch; c++) {
            if (!lev[c][sb])
                continue;
            int s[3];
            if (layer == 1)
                s[0] = s[1] = s[2] = (int)vxm_get(&b, 6);
            else
                switch (scfsi[c][sb]) {
                case 0:
                    s[0] = (int)vxm_get(&b, 6);
                    s[1] = (int)vxm_get(&b, 6);
                    s[2] = (int)vxm_get(&b, 6);
                    break;
                case 1:
                    s[0] = s[1] = (int)vxm_get(&b, 6);
                    s[2] = (int)vxm_get(&b, 6);
                    break;
                case 2:
                    s[0] = s[1] = s[2] = (int)vxm_get(&b, 6);
                    break;
                default:
                    s[0] = (int)vxm_get(&b, 6);
                    s[1] = s[2] = (int)vxm_get(&b, 6);
                    break;
                }
            for (int k = 0; k < 3; k++)
                scf[c][sb][k] = s[k] == 63 ? 0 : (float)(2.0 * pow(2.0, -s[k] / 3.0));
        }
    /* the samples: Layer I 12 per subband, Layer II 3 x 12 groups of 3 */
    static float sbuf[2][18][32];
    float norm[12][32]; /* the left channel's values before scaling, for shared subbands */
    int nslots = layer == 1 ? 12 : 36;
    for (int t0 = 0; t0 < nslots; t0 += 12) {
        memset(sbuf, 0, sizeof sbuf);
        for (int t = 0; t < 12; t += layer == 1 ? 1 : 3) {
            int part = t0 / 12;
            for (int sb = 0; sb < sblimit; sb++)
                for (int c = 0; c < nch; c++) {
                    int n = lev[c][sb];
                    if (!n)
                        continue;
                    if (c == 1 && sb >= bound) {
                        /* the same samples as the left channel, its own scalefactor */
                        for (int k = 0; k < (layer == 1 ? 1 : 3); k++)
                            sbuf[1][t + k][sb] = norm[t + k][sb] * scf[1][sb][part];
                        continue;
                    }
                    int v[3], cnt = layer == 1 ? 1 : 3;
                    if (n == 3 || n == 5 || n == 9) {
                        int bits = n == 3 ? 5 : n == 5 ? 7 : 10;
                        int code = (int)vxm_get(&b, bits);
                        for (int k = 0; k < 3; k++) {
                            v[k] = code % n;
                            code /= n;
                        }
                    } else {
                        int bits = 0;
                        while ((1 << bits) < n + 1)
                            bits++;
                        for (int k = 0; k < cnt; k++)
                            v[k] = (int)vxm_get(&b, bits);
                    }
                    for (int k = 0; k < cnt; k++) {
                        float x = (float)(2 * v[k] - (n - 1)) / (float)n;
                        norm[t + k][sb] = x;
                        sbuf[c][t + k][sb] = x * scf[c][sb][part];
                    }
                }
        }
        vxm_output(d, sbuf, 12, nch, pcm + t0 * 32 * nch);
    }
    return 1;
}

/* ---- finding frames */

/* do the next frames follow where they should? */
static int vxm_follow(const uint8_t *h, int n, int fb) {
    int i = 0, k;
    for (k = 0; k < 10; k++) {
        i += vxm_fbytes(h + i, fb) + vxm_padding(h + i);
        if (i + 4 > n)
            return k > 0;
        if (!vxm_same(h, h + i))
            return 0;
    }
    return 1;
}
/* the first frame in data: its offset (n if none), its size with padding to *size */
static int vxm_find(const uint8_t *p, int n, int *free_bytes, int *size) {
    for (int i = 0; i < n - 4; i++) {
        const uint8_t *h = p + i;
        if (!VXM_HDR_OK(h))
            continue;
        int fb = vxm_fbytes(h, *free_bytes), fp = fb + vxm_padding(h);
        /* free format: the distance to the next matching header */
        for (int k = 4; !fb && k < 2304 && i + 2 * k < n - 4; k++)
            if (vxm_same(h, h + k)) {
                int f1 = k - vxm_padding(h), nf = f1 + vxm_padding(h + k);
                if (i + k + nf + 4 > n || !vxm_same(h, h + k + nf))
                    continue;
                fp = k;
                fb = f1;
                *free_bytes = f1;
            }
        if ((fb && i + fp <= n && vxm_follow(h, n - i, fb)) || (!i && fp == n)) {
            *size = fp;
            return i;
        }
        *free_bytes = 0;
    }
    *size = 0;
    return n;
}

/* One frame from data (n bytes): the samples per channel it gave (0 if none), pcm gets them
   interleaved (pcm may be NULL to only walk the frames). info->frame_bytes says how far to go
   on; 0 means more data is needed. */
static int vxm_decode(vxm_dec *d, const uint8_t *p, int n, short *pcm, vxm_info *info) {
    vxm_tables();
    int i = 0, size = 0;
    if (n > 4 && d->header[0] == 0xff && vxm_same(d->header, p)) {
        size = vxm_fbytes(p, d->free_bytes) + vxm_padding(p);
        if (size != n && (size + 4 > n || !vxm_same(p, p + size)))
            size = 0;
    }
    if (!size) {
        vxm_reset(d);
        i = vxm_find(p, n, &d->free_bytes, &size);
        if (!size || i + size > n) {
            info->frame_bytes = i;
            return 0;
        }
    }
    const uint8_t *h = p + i;
    memcpy(d->header, h, 4);
    info->frame_bytes = i + size;
    info->frame_offset = i;
    info->channels = (h[3] >> 6) == 3 ? 1 : 2;
    info->hz = vxm_hz(h);
    info->layer = vxm_layer(h);
    info->bitrate_kbps = vxm_kbps(h);
    if (!pcm)
        return vxm_samples(h);
    int r = info->layer == 3 ? vxm_layer3(d, h, h, size, pcm) : vxm_layer12(d, h, h, size, pcm);
    if (r < 0) {
        vxm_init(d);
        return 0;
    }
    return r ? vxm_samples(h) : 0;
}
#endif
