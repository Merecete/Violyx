/* The root of the network part of Violyx-BASIC (made by tools/mkbasnet.c and build.c): what
 * vxh_request of helpers/vxhttps.c needs stays, the rest of Mbed TLS goes.
 * SPDX-License-Identifier: BSD-3-Clause */
#define BAS_NETROOT ".text\n.globl bas_netroot\nbas_netroot:\n\tcall vxh_request\n\tret\n"
