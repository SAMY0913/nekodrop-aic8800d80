// SPDX-License-Identifier: GPL-2.0-only
// Accept only AirDrop Bonjour and its local link-local HTTPS session.
// One normalized IPv6 packet, no fragments, arbitrary protocols or IP routing.
#pragma once
enum air_kind { NONE, MDNS, HTTPS };
struct air_counts {
    unsigned data, ipv6, mdns, https, syn, directed, queries, undecoded;
    unsigned synack, invalid_tcp, resets, other_tcp, short_payload;
};
static bool valid_tcp(const uint8_t *ip,size_t payload){
    uint32_t sum=(uint32_t)payload+6;
    for(size_t i=8;i<40+payload;i+=2) {
        sum+=(uint32_t)ip[i]<<8;
        if(i+1<40+payload)sum+=ip[i+1];
    }
    while(sum>>16)sum=(sum&65535)+(sum>>16);
    return sum==65535;
}
static unsigned be16(const uint8_t *q){return ((unsigned)q[0]<<8)|q[1];}
static HANDLE pin_binary(const WCHAR *path,const BYTE expected[32],DWORD required);
#include "client_flow.h"
static bool eui(const uint8_t *ip,const uint8_t *mac) {
    const uint8_t prefix[8]={0xfe,0x80};
    return !memcmp(ip,prefix,8) && ip[8]==(mac[0]^2) &&
        !memcmp(ip+9,mac+1,2) && ip[11]==0xff && ip[12]==0xfe && !memcmp(ip+13,mac+3,3);
}
static bool service_name(const uint8_t *p,size_t n){
    const uint8_t svc[]={8,'_','a','i','r','d','r','o','p',4,'_','t','c','p'};
    for(size_t i=0;i+sizeof(svc)<=n;i++)if(!memcmp(p+i,svc,sizeof(svc)))return true;
    return false;
}
static enum air_kind air_packet(const uint8_t *f,size_t *size,const uint8_t *self,
                                bool sent,struct air_counts *count){
    size_t n=*size;
    if(n<40 || (f[0]!=8 && f[0]!=0x88))return NONE;
    count->data++;
    const uint8_t bssid[]={0,0x25,0,0xff,0x94,0x73};
    if((f[1]&0x47) || memcmp(f+16,bssid,6) || (f[10]&1) ||
       ((memcmp(f+10,self,6)==0)!=sent))return NONE;
    size_t off=f[0]==8?24:26;
    if(off==26 && (f[24]&0x80)){count->undecoded++;return NONE;}
    const uint8_t llc[]={0xaa,0xaa,3,0,0x17,0xf2,8,0,3,4};
    if(n<off+56 || memcmp(f+off,llc,sizeof(llc)) || be16(f+off+14)!=0x86dd)return NONE;
    const uint8_t *ip=f+off+16;
    size_t pay=be16(ip+4), len=off+56+pay;
    if((ip[0]>>4)!=6 || len>n || n-len>7 || pay>1460 || !eui(ip+8,f+10))return NONE;
    count->ipv6++;
    const uint8_t group[]={0x33,0x33,0,0,0,0xfb};
    const uint8_t group_ip[]={0xff,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0xfb};
    bool multicast=!memcmp(ip+24,group_ip,16) && !memcmp(f+4,group,6);
    if(!multicast && (!eui(ip+24,f+4) || (!sent && memcmp(f+4,self,6))))return NONE;
    const uint8_t *tp=ip+40;
    if(ip[6]==17 && pay>=20 && be16(tp+4)==pay && be16(tp)==5353 && be16(tp+2)==5353 &&
       service_name(tp+20,pay-20)){
        if(!(tp[10]&128))count->queries++;
        count->mdns++;
        if(!multicast)count->directed++;
        *size=len;
        return MDNS;
    }
    if(ip[6]==6)count->other_tcp++;
    if(!multicast && ip[6]==6 && pay>=20 && (tp[12]>>4)>=5 && (tp[12]>>4)*4u<=pay) {
        if(!valid_tcp(ip,pay)){count->invalid_tcp++;return NONE;}
        if(be16(tp+(sent?0:2))!=8771 && !client_flow_allowed(ip,tp,sent))return NONE;
        count->other_tcp--;
        count->https++;
        if((tp[13]&0x12)==2)count->syn++;
        if((tp[13]&0x12)==0x12)count->synack++;
        if(tp[13]&4)count->resets++;
        if(pay>(tp[12]>>4)*4u)count->short_payload++;
        *size=len;return HTTPS;
    }
    return NONE;
}
static void ip_report(const char *direction,const struct air_counts *s) {
    printf("%s data=%u ipv6=%u airdrop_mdns=%u queries=%u directed_mdns=%u https=%u syn=%u aggregate=%u\n",
        direction,s->data,s->ipv6,s->mdns,s->queries,s->directed,s->https,s->syn,s->undecoded);
    printf("%s synack=%u bad_tcp_checksum=%u resets=%u other_tcp=%u payload_segments=%u\n",
        direction,s->synack,s->invalid_tcp,s->resets,s->other_tcp,s->short_payload);
}
