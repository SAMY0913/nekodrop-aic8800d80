// SPDX-License-Identifier: GPL-2.0-only
// On-demand AWDL test. Only firmware control uses OUT 02.
#pragma once
enum { RESET_MAC=0, START=2, ADD_VIF=6, REMOVE_VIF=8,
       ME_CONFIG=5<<10, ME_CHANNELS=ME_CONFIG+2, MON_CHANNEL=ME_CONFIG+17 };
static void put16(uint8_t *b,unsigned x){ b[0]=(uint8_t)x; b[1]=(uint8_t)(x>>8); }
#include "bridge.h"
#include <bcrypt.h>
#include <mmsystem.h>
static bool pad_timing;
static bool home_timing;
static bool large_mode;
static bool managed_mode;
static bool wide_mode;
static HANDLE controller;
static bool local_session(uint8_t *address) {
    char token[52]={0};
    if(home_timing && GetEnvironmentVariableA("AIC_RUN_ID",token,sizeof(token))==48){
        for(unsigned i=0;i<48;i++)
            if(!((token[i]>='0' && token[i]<='9') || (token[i]>='A' && token[i]<='F')))return false;
        BYTE digest[32];
        DWORD size=sizeof(digest);
        if(!CryptHashCertificate2(L"SHA256",0,NULL,(BYTE *)token,48,digest,&size) || size!=32)return false;
        // Locally administered unicast, independent of the network adapter.
        memcpy(address,digest,5);
        return true;
    }
    return BCryptGenRandom(NULL,address,5,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0;
}
struct stats { unsigned records,monitor,action,versioned,bad; };

// Inspect only AWDL discovery metadata. Never keep addresses, SSIDs or user data.
static void count_apple(struct record r,struct stats *s) {
    if(r.control || r.len<RX_PREFIX) return;
    ++s->records;
    if(!(r.p[48]&0x80)) return; // hw_rxhdr.is_monitor_vif
    ++s->monitor;
    const uint8_t *f=r.p+RX_PREFIX;
    size_t n=r.len-RX_PREFIX;
    static const uint8_t apple[]={0x7f,0,0x17,0xf2,8};
    if(n<40 || f[0]!=0xd0 || memcmp(f+24,apple,sizeof(apple)))return;
    ++s->action;
    // Count complete type-21 version TLVs separately from OUI matches.
    for(size_t off=40; n-off>=3;) {
        size_t len=rd16(f+off+1);
        if(len>n-off-3) return;
        if(f[off]==21 && len>=2){++s->versioned;return;}
        off+=3+len;
    }
}
static bool exchange(struct transport *t,uint16_t op,const uint8_t *body,unsigned len,
                     uint8_t *answer,unsigned want) {
    uint8_t cmd[272]={0};
    if(len>256 || !((op==RESET_MAC && len==0 && want==0) ||
        (op==ME_CONFIG && len==112 && want==0) ||
        (op==ME_CHANNELS && len==254 && want==0) ||
        (op==START && len==72 && want==0) ||
        (op==ADD_VIF && len==10 && body[0]==4 && want==2) ||
        (op==REMOVE_VIF && len==1 && want==0) ||
        (op==MON_CHANNEL && len==14 && want==12))) return false;
    put16(cmd,12+len);cmd[2]=0x11;put16(cmd+8,op);put16(cmd+10,op>>10);
    cmd[12]=DRIVER_TASK;put16(cmd+14,len);if(len)memcpy(cmd+16,body,len);
    ULONG n=0;
    if(!WinUsb_WritePipe(t->usb,MSG_OUT,cmd,16+len,&n,NULL) || n!=16+len) {
        fprintf(stderr,"control %04x failed (%lu)\n",op,GetLastError());return false;
    }
    const ULONGLONG stop=GetTickCount64()+1500;
    while(GetTickCount64()<stop) {
        uint8_t buf[32768];
        if(!WinUsb_ReadPipe(t->usb,BUS_IN,buf,sizeof(buf),&n,NULL)) {
            DWORD e=GetLastError();
            if(e==ERROR_SEM_TIMEOUT || e==ERROR_TIMEOUT)continue;
            fprintf(stderr,"control %04x read failed (%lu)\n",op,e);return false;
        }
        const uint8_t *p=buf;size_t left=n;
        struct record r;
        while(next_record(&p,&left,&r)==1) {
            if(!r.control || r.len<16 || (r.p[2]&0x7f)!=0x11 || rd16(r.p+4)!=op+1)continue;
            size_t got=rd16(r.p+10);
            printf("confirmation %04x length=%zu\n",op+1,got);
            if(got!=want || r.len<16+got)return false;
            if(got)memcpy(answer,r.p+16,got);
            return true;
        }
    }
    fprintf(stderr,"no confirmation for %04x\n",op);return false;
}
static bool listen_window(struct transport *t, unsigned ms,struct bridge *b) {
    struct stats stats={0};
    bool ok=true, reading=false;
    ULONGLONG closing=0;
    OVERLAPPED io={0};
    uint8_t data[32768];
    bool precise=b && b->precise;
    if(precise){
        io.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
        if(!io.hEvent)return false;
    }
    bool tick=precise && timeBeginPeriod(1)==TIMERR_NOERROR;
    ULONGLONG until=GetTickCount64()+ms;
    ULONGLONG checked=0;
    WCHAR cancel[MAX_PATH];
    DWORD used=GetModuleFileNameW(NULL,cancel,MAX_PATH);
    WCHAR *name=used && used<MAX_PATH?wcsrchr(cancel,L'\\'):NULL;
    if(name)wcscpy(name+1,L"end-session.flag");
    while((b && (b->large || b->managed)) || GetTickCount64()<until) {
        if(b && b->service && name && GetTickCount64()-checked>=250){
            checked=GetTickCount64();
            if((controller && WaitForSingleObject(controller,0)!=WAIT_TIMEOUT) ||
                GetFileAttributesW(cancel)!=INVALID_FILE_ATTRIBUTES){
                if(!b->home)break;
                // OWL sends multicast traffic only in selected slots. Let the
                // mDNS TTL-zero goodbye leave before bringing down awdl0.
                if(!closing)closing=GetTickCount64()+1350;
                if(GetTickCount64()>=closing)break;
            }
        }
        if(b && !drain(b)){ok=false;break;}
        ULONG n=0;
        if(precise){
            // Reuse one outstanding USB read. The radio pipe remains
            // serviceable while the device is silent. Never poll-cancel.
            if(!reading){
                ResetEvent(io.hEvent);
                if(!WinUsb_ReadPipe(t->usb,BUS_IN,data,sizeof(data),NULL,&io)
                    && GetLastError()!=ERROR_IO_PENDING){ok=false;break;}
                reading=true;
            }
            DWORD wait=WaitForSingleObject(io.hEvent,1);
            if(wait==WAIT_TIMEOUT)continue;
            if(wait!=WAIT_OBJECT_0){ok=false;break;}
            reading=false;
            if(!WinUsb_GetOverlappedResult(t->usb,&io,&n,TRUE)){
                DWORD e=GetLastError();
                if(e==ERROR_SEM_TIMEOUT || e==ERROR_TIMEOUT)continue;
                fprintf(stderr,"overlapped RX error %lu\n",e);ok=false;break;
            }
        }else if(!WinUsb_ReadPipe(t->usb,BUS_IN,data,sizeof(data),&n,NULL)){
            DWORD e=GetLastError();
            if(e==ERROR_SEM_TIMEOUT || e==ERROR_TIMEOUT) continue;
            fprintf(stderr,"RX error %lu\n",e);ok=false;break;
        }
        const uint8_t *p=data;size_t left=n;
        struct record r;
        int state;
        while((state=next_record(&p,&left,&r))==1) {
            if(b && r.control)completion(b,r);
            count_apple(r,&stats);
            unsigned prev=b?b->inbound.short_payload:0;
            if(b && !r.control && (r.p[48]&0x80) &&
               !send_discovery(b,r.p+RX_PREFIX,r.len-RX_PREFIX)){ok=false;break;}
            // Only count validated, incoming AirDrop TCP payload. No raw logging.
            if(b && b->large && b->inbound.short_payload!=prev && r.len>RX_PREFIX+1){
                unsigned format=r.p[12]&15,width=(r.p[12]>>4)&7;
                b->rx_payload++;b->rx_retry+=!!(r.p[RX_PREFIX+1]&8);
                b->rx_width[width<3?width:3]++;
                b->rx_format[format<2?0:format<4?1:format==4?2:format<8?3:4]++;
                if(format<2)b->rx_leg[r.p[16]>>4]++;
                else if(format<8)b->rx_mcs[r.p[format<4?19:format==4?21:24]&15]++;
            }
        }
        if(!ok)break;
        if(state<0)stats.bad++;
    }
    if(reading){
        ULONG ignored;
        CancelIoEx(t->file,&io);
        WinUsb_GetOverlappedResult(t->usb,&io,&ignored,TRUE);
    }
    if(io.hEvent)CloseHandle(io.hEvent);
    if(tick)timeEndPeriod(1);
    printf("RX records=%u monitor=%u AWDL=%u with_version=%u incomplete=%u\n",
        stats.records,stats.monitor,stats.action,stats.versioned,stats.bad);
    return ok;
}
static bool channels(struct transport *t, const struct fw_info *v,bool with_phone,bool engine,bool cn,unsigned service) {
    // Match the firmware and RF revision observed on this exact board.
    if(v->lmac!=0x06090101 || v->phy1!=0x5ee24111 || v->mac1!=0x2fdfb ||
       v->vifs!=4){fprintf(stderr,"Unreviewed board. No mode change.\n");return false;}
    // Use the normal Wi-Fi MAC lifecycle, not a second START on a running MAC.
    // No USB bus reset, Bluetooth commands, firmware downloads or flash writes.
    if(!exchange(t,RESET_MAC,NULL,0,NULL,0))return false;
    struct fw_info after={0};
    if(!probe(t,&after) || after.lmac!=v->lmac || after.phy1!=v->phy1)return false;
    uint8_t me[112]={0}, table[254]={0};
    if(wide_mode){
        // This board reports one spatial stream, VHT and 80 MHz on PHY1.
        // Keep the approved primary and reject a different board or country.
        if(!large_mode || !cn || service!=149 || ((v->phy1>>24)&3)!=2 ||
           !(v->phy1&0x00400000) || ((v->phy1>>8)&15)!=1)return false;
        put16(me,0x62);me[3]=0xff;
        put16(me+32,0x20);put16(me+36,0xfffe);put16(me+40,0xfffe);
        me[102]=2;me[103]=1;me[104]=1;
    }
    // Only one permitted channel in each CN trial. mac_chan_def has a 6-byte stride.
    const unsigned mhz[]={2437,5220,5745};
    size_t first=(service==149)?2:0;
    for(size_t k=first;k<(cn?first+1:3u);k++){
        uint8_t *row=table+(k==0?0:6*(cn?14:13+k));
        put16(row,mhz[k]);row[2]=k!=0;row[3]=cn?0:1;
    }
    table[252]=first?0:1;table[253]=cn?(first?1:0):2;
    if(wide_mode){
        // Non-DFS CN 149/153/157/161; do not raise the power request.
        for(unsigned i=0;i<4;i++){
            uint8_t *row=table+(14+i)*6;
            put16(row,5745+i*20);row[2]=1;
        }
        table[253]=4;
    }
    if(!exchange(t,ME_CONFIG,me,sizeof(me),NULL,0) ||
       !exchange(t,ME_CHANNELS,table,sizeof(table),NULL,0))return false;
    uint8_t start[72]={0}, vif[10]={4,0,2,0x36,0x8b,0x8d,0x81,0x02,0,0};
    if(service && !local_session(vif+3))return false;
    // Karst identity coefficients, per rwnx_cfgfile.c defaults.
    for(int n=0;n<8;n++)start[4*n+3]=1;
    put16(start+64,300);put16(start+68,20);
    uint8_t reply[12]={0};
    if(!exchange(t,START,start,sizeof(start),NULL,0))return false;
    if(!exchange(t,ADD_VIF,vif,sizeof(vif),reply,2)){
        exchange(t,RESET_MAC,NULL,0,NULL,0);return false;
    }
    printf("monitor status=%u index=%u\n",reply[0],reply[1]);
    if(reply[0]!=0 || reply[1]>=v->vifs) {
        exchange(t,RESET_MAC,NULL,0,NULL,0);return false;
    }
    uint8_t idx=reply[1];
    bool ok=true;
    for(size_t k=first;k<(cn?first+1:3u) && ok;k++){
        if(engine && k==1) continue;
        uint8_t config[14]={0};
        config[0]=(k!=0);put16(config+2,mhz[k]);put16(config+4,mhz[k]);
        if(wide_mode){config[1]=2;put16(config+4,5775);}
        config[9]=cn?0:1; // CN only, 20 MHz, request 0 dBm
        config[10]=1;
        config[12]=service?1:0; // firmware ACK only for this session's own address
        if(!exchange(t,MON_CHANNEL,config,sizeof(config),reply,12)){ok=false;break;}
        printf("requested=%u MHz index=%u confirmed=%u MHz\n",mhz[k],reply[0],rd16(reply+4));
        if(reply[0]==255 || rd16(reply+4)!=mhz[k]){ok=false;break;}
        if(engine){
            struct bridge b={.service=service!=0,.precise=pad_timing,.home=home_timing,.large=large_mode,.managed=managed_mode,.window={.limit=2}};
            if(service)memcpy(b.local,vif+2,6);
            if(cn){
                ULONG ms=120;
                ULONG input_ms=pad_timing?120:service?5:ms;
                printf("bandwidth_code=%u center_mhz=%u flags=%u\n",reply[3],rd16(reply+6),reply[11]);
                if(reply[2]!=(k!=0) || reply[3]!=(wide_mode?2:0) || rd16(reply+4)!=mhz[k] ||
                   rd16(reply+6)!=(wide_mode?5775:mhz[k]) || reply[11]!=0 ||
                   !WinUsb_SetPipePolicy(t->usb,1,PIPE_TRANSFER_TIMEOUT,sizeof(ms),&ms) ||
                   !WinUsb_SetPipePolicy(t->usb,BUS_IN,PIPE_TRANSFER_TIMEOUT,sizeof(input_ms),&input_ms)){
                    fprintf(stderr,"no matching active channel confirmation, flags=%u\n",reply[11]);
                    ok=false;break;
                }
                b.discovery=t->usb;b.vif=idx;b.approved=true;b.wide=wide_mode;
                if(home_timing){
                    UCHAR terminate=1;
                    b.usb_zlp=WinUsb_SetPipePolicy(t->usb,1,SHORT_PACKET_TERMINATE,sizeof(terminate),&terminate)!=0;
                }
                b.cutoff=controller?UINT64_MAX:GetTickCount64()+(home_timing?260000:service?122000:12000);
            }
            ok=start_engine(&b,k==0?6:149) && listen_window(t,home_timing?263000:service?125000:cn?15000:10000,&b);
            ok=stop_engine(&b) && ok;
        }else ok=listen_window(t,with_phone?(k==2?12000:4000):800,NULL);
    }
    bool closed=exchange(t,REMOVE_VIF,&idx,1,NULL,0);
    bool reset=exchange(t,RESET_MAC,NULL,0,NULL,0);
    return closed && reset && ok;
}
