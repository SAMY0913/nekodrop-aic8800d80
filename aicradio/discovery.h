// SPDX-License-Identifier: GPL-2.0-only
// Short interoperability trial, only for the locally installed NekoDrop 3.6.3.
// No caller-supplied frame, file, destination, interface, power or rate controls.
#pragma once
#include <wincrypt.h>
static HANDLE pin_binary(const WCHAR *path,const BYTE expected[32],DWORD required) {
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(h==INVALID_HANDLE_VALUE)return NULL;
    DWORD len=GetFileSize(h,NULL),got=0,n=32;
    BYTE digest[32],*data=len==required?malloc(len):NULL;
    bool ok=data && ReadFile(h,data,len,&got,NULL) && got==len &&
        CryptHashCertificate2(L"SHA256",0,NULL,data,len,digest,&n) &&
        n==32 && !memcmp(digest,expected,32);
    free(data);
    if(!ok){CloseHandle(h);return NULL;}
    return h;
}
static HANDLE pin_wintun(const WCHAR *path){
    const BYTE expected[]={0xe5,0xda,0x84,0x47,0xdc,0x2c,0x32,0x0e,0xdc,0x0f,0xc5,0x2f,0xa0,0x18,0x85,0xc1,
        0x03,0xde,0x8c,0x11,0x84,0x81,0xf6,0x83,0x64,0x3c,0xac,0xc3,0x22,0x0d,0xaf,0xce};
    return pin_binary(path,expected,427552);
}
static HANDLE pin_engine(const WCHAR *path) {
    const BYTE expected[]={0xe9,0x1e,0xa2,0x14,0xfc,0xa0,0x17,0xd2,
        0xd0,0xa7,0x1b,0xe0,0x65,0xc1,0xaf,0xa2,0x65,0xc4,0x20,0x00,
        0x47,0x9d,0x1f,0x27,0x15,0x9a,0xd2,0x4c,0x8c,0xde,0x37,0x65};
    return pin_binary(path,expected,245354);
}
// Only the two OWL discovery messages with the locally generated sender,
// standard broadcast destination, AWDL BSSID, sync and version fields.
static bool own_announcement(const struct bridge *b,const uint8_t *f,size_t n) {
    static const uint8_t broadcast[]={255,255,255,255,255,255};
    if(!apple_action(f,n) || n>900 || f[1] || memcmp(f+4,broadcast,6) ||
       b->addr!=1 || (b->address[0]&3)!=2 || memcmp(f+10,b->address,6))return false;
    bool sync=false,version=false,election=false;
    for(size_t off=40;off<n;){
        if(n-off<3)return false;
        size_t size=rd16(f+off+1);
        if(size>n-off-3)return false;
        switch(f[off]){
        case 4: sync=size>=32;break;
        case 21:version=size==2;break;
        case 24:election=size>=40;break;
        case 5:case 6:case 7:case 12:case 16:case 17:case 18:case 20:break;
        default:return false;
        }
        off+=size+3;
    }
    return sync && version && election;
}
// Discovery is bounded independently. An upload generates many ordinary
// TCP acknowledgements. They must not consume the discovery budget.
static bool budget_ok(bool service,bool home,unsigned total,unsigned ip_count,enum air_kind kind) {
    if(!service)return total<48;
    if(!home)return total<2048;
    if(total>=65535 || ip_count>total)return false;
    return kind!=NONE || total-ip_count<2048;
}
static bool discovery_step(struct bridge *b,const uint8_t *f,size_t n) {
    struct air_counts ignored={0};
    enum air_kind kind=b->service && n && (f[0]==8 || f[0]==0x88) && b->addr==1 ?
            air_packet(f,&n,b->address,true,&ignored):NONE;
    bool ip=kind!=NONE;
    if(!ip && !own_announcement(b,f,n))return true;
    if(!ip)b->eligible++;
    const ULONGLONG now=GetTickCount64();
    if(!b->discovery || !b->approved || !b->rx ||
       now-b->last_peer>1200 || (!ip && now-b->last_out<(b->service?65u:140u)) || now>=b->cutoff)return true;
    if(b->large){
        if(!flow_ready(&b->window))return true;
    }else{
        if((!b->managed && !budget_ok(b->service,b->home,b->sent,b->service_sent,kind)) || b->failures)return true;
        if(b->sent!=b->confirmed){if(ip)b->delayed++;return true;}
    }
    // The ticket is separate from file length and assigned only by this driver.
    uint8_t msg[1600]={0};
    ULONG bytes=(ULONG)((32+n+3)&~(size_t)3),wrote=0;
    if(bytes%512==0 && !b->usb_zlp){b->boundary_skips++;return true;}
    put16(msg,bytes);msg[2]=1;
    put16(msg+4,(unsigned)n);
    uint32_t id=b->large?b->window.next:ticket_id(b->submitted_total);
    put16(msg+8,id);put16(msg+10,(id>>16)|0x8000u);
    msg[26]=3;msg[27]=255;msg[28]=b->vif;msg[29]=255;
    msg[30]=8;
    memcpy(msg+32,f,n);
    uint64_t submitted_at=wall_us();
    if(!WinUsb_WritePipe(b->discovery,1,msg,bytes,&wrote,NULL) || wrote!=bytes){
        b->failures++;return false;
    }
    b->sent++;
    b->pending_unicast=ip && !(f[4]&1);
    b->pending_fresh=false;
    if(b->pending_unicast){
        unsigned ch=0;
        for(unsigned i=0;i<16;i++)if(b->recent[i].count && !memcmp(f+4,b->recent[i].address,6)){
            ch=advertised(&b->recent[i].clock,submitted_at);
            if(submitted_at-b->recent[i].rx_us<5500){b->peer_tx++;b->pending_fresh=true;}
            if(hold_for_slot(&b->recent[i].clock,b->channel,submitted_at))b->off_slot++;
            break;
        }
        b->uni_sent++;
        b->last_group=ch==6?0:ch==44?1:ch==149?2:3;
        b->slot_dist[b->last_group]++;
    }
    if(ip)b->service_sent++;else b->last_out=now;
    b->submitted_total++;
    if(ip)b->ip_total++;
    if(b->large)flow_add(&b->window,now,b->pending_unicast,b->pending_fresh,b->last_group);
    return true;
}
static void completion(struct bridge *b,struct record r){
    if(!b->discovery || !r.control || r.len<12 || (r.p[2]&0x7f)!=0x12)return;
    if(b->large){
        struct transfer_ticket ticket;
        if(!flow_take(&b->window,rd32(r.p+8),&ticket))return;
        b->pending_unicast=ticket.unicast;b->pending_fresh=ticket.fresh;b->last_group=ticket.group;
        if(ticket.unicast)flow_result(&b->window,(rd32(r.p+4)&15)==9);
    }else if(b->confirmed==b->sent || rd32(r.p+8)!=ticket_id(b->confirmed))return;
    b->confirmed++;
    if(b->pending_unicast)b->uni_confirm++;
    uint32_t status=rd32(r.p+4);
    if((status&7)!=1)b->failures++;
    else {
        b->done++;
        if(b->pending_unicast && (status&8)){b->data_acked++;b->slot_ack[b->last_group]++;if(b->pending_fresh)b->peer_ack++;}
    }
}
// A peer naming our session address in its election or sync metadata is
// stronger evidence than a local transmit completion. Never log identifiers.
static bool referenced(const struct bridge *b,const uint8_t *f,size_t n){
    if(!b->sent || !apple_action(f,n) || !memcmp(f+10,b->address,6))return false;
    for(size_t off=40;n-off>=3;){
        size_t len=rd16(f+off+1);
        if(len>n-off-3)return false;
        const uint8_t *v=f+off+3;
        if(f[off]==24 && len>=40 && (!memcmp(v,b->address,6)||!memcmp(v+6,b->address,6)))return true;
        if(f[off]==20 && !(len%6))
            for(size_t i=0;i<len;i+=6)if(!memcmp(v+i,b->address,6))return true;
        off+=len+3;
    }
    return false;
}
