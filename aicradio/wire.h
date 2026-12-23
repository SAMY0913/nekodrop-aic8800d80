// SPDX-License-Identifier: GPL-2.0-only
// AIC USB wire layout. See rwnx_cmds.c, lmac_msg.h, ipc_shared.h and
// aicwf_txrxif.c in the D80 driver pinned in README.md. No C bitfield ABI.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "radio_link.h"
_Static_assert(sizeof(struct radio_link_header)==8 && RADIO_LINK_VERSION==3, "radio ABI");
static uint16_t rd16(const uint8_t *p) { return p[0] | ((uint16_t)p[1]<<8); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | ((uint32_t)rd16(p+2)<<16); }

enum { FW_VERSION_REQ=4, FW_VERSION_CFM=5, DRIVER_TASK=100, RX_PREFIX=60 };
/* Four-byte USB header, reserved word, MM_VERSION_REQ with zero parameters. */
static const uint8_t version_req[] = {12,0,0x11,0, 0,0,0,0, FW_VERSION_REQ,0,0,0, DRIVER_TASK,0,0,0};
struct fw_info {
    uint32_t lmac,mac1,mac2,phy1,phy2,features;
    uint16_t stations;
    uint8_t vifs;
};
struct record { const uint8_t *p; size_t len; bool control; };
// The message length excludes the bus header; data length excludes the RX descriptor.
static int next_record(const uint8_t **p, size_t *n, struct record *r) {
    if (!*n) return 0;
    if (*n < 4) return -1;
    size_t len=rd16(*p);
    if (!len) {
        for (size_t i=0;i<*n;i++) if ((*p)[i]) return -1;
        *n=0; return 0;
    }
    bool ctl=((*p)[2]&0x10)!=0;
    size_t end=len+(ctl?4:RX_PREFIX);
    if (end>*n) return -1;
    size_t step=ctl && end!=*n ? ((end+3)&~(size_t)3) : end;
    if (step>*n) return -1;
    *r=(struct record){*p,end,ctl};
    *p+=step; *n-=step;
    return 1;
}
static bool version_reply(struct record r, struct fw_info *fw) {
    const uint8_t *m=r.p;
    // ipc_e2a_msg calls the next two fields dummy_dest_id / dummy_src_id.
    // The Windows-loaded firmware does not echo the request task numbers.
    if (!r.control || r.len<16 || (m[2]&0x7f)!=0x11 ||
        rd16(m+4)!=FW_VERSION_CFM)
        return false;
    size_t len=rd16(m+10);
    if (len!=28 || r.len!=16+len) return false;
    const uint8_t *v=m+16;
    struct fw_info out={rd32(v),rd32(v+4),rd32(v+8),rd32(v+12),
                        rd32(v+16),rd32(v+20),rd16(v+24),v[26]};
    if (!out.lmac || out.lmac==UINT32_MAX || !out.vifs) return false;
    *fw=out; return true;
}
