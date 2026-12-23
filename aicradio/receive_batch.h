// SPDX-License-Identifier: GPL-2.0-only
// Decode only the current session's received AWDL QoS batches. Each item
// still goes through the ordinary IPv6, TCP checksum and endpoint checks.
// See scripts/patch-awdl.py §9 (Apple's additional RFC 1042 header).
#pragma once
struct part {const uint8_t *p;size_t n;};
static bool inner_llc(struct part *part,const uint8_t *sub,bool *wrapped) {
    static const uint8_t outer[]={0xaa,0xaa,3,0,0,0};
    static const uint8_t awdl[]={0xaa,0xaa,3,0,0x17,0xf2,8,0,3,4};
    *wrapped=false;
    if(part->n>=8 && !memcmp(part->p,outer,6)){
        size_t len=be16(part->p+6);
        if(len<16 || len>=1536 || len>part->n-8)return false;
        part->p+=8;part->n=len;*wrapped=true;
        if(len>=30 && memcmp(part->p,awdl,sizeof(awdl)) && !memcmp(sub,part->p,12)){
            size_t inner=be16(part->p+12);
            if(inner<16 || inner>len-14)return false;
            part->p+=14;part->n=inner;
        }
    }
    return part->n>=56 && part->n<=1520 && !memcmp(part->p,awdl,sizeof(awdl));
}
typedef bool (*rx_consumer)(struct bridge *,const uint8_t *,size_t);
static bool receive_batch(struct bridge *b,const uint8_t *f,size_t n,rx_consumer consume) {
    const uint8_t bssid[]={0,0x25,0,0xff,0x94,0x73};
    struct batch_counts *c=&b->batch;
    if(n<26 || n>16384 || f[0]!=0x88 || (f[1]&0x47) || !(f[24]&128) ||
       memcmp(f+16,bssid,6) || memcmp(f+4,b->address,6) ||
       (f[10]&1) || !memcmp(f+10,b->address,6))return true;
    c->batches++;
    size_t off=26+((f[1]&128)?4:0);
    unsigned parts=0;
    while(off<n && n-off>7 && parts++<64) {
        if(n-off<14){c->bad_length++;break;}
        const uint8_t *sub=f+off;
        size_t len=be16(sub+12);
        if(!len || len>n-off-14){c->bad_length++;break;}
        struct part item={sub+14,len};bool wrap;
        if(memcmp(sub,f+4,12))c->wrong_peer++;
        else if(!inner_llc(&item,sub,&wrap))c->bad_header++;
        else {
            uint8_t normalized[1544];
            memcpy(normalized,f,24);
            normalized[0]=8;
            normalized[1]&=0x7f;
            memcpy(normalized+24,item.p,item.n);
            c->wrapped+=wrap;c->subframes++;
            unsigned before=b->data_delivered;
            if(!consume(b,normalized,24+item.n))return false;
            c->filtered+=before==b->data_delivered;
        }
        off+=14+len;
        if(n-off<=7)break;
        off+=(4-(14+len)%4)%4;
    }
    return true;
}
