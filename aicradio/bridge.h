// SPDX-License-Identifier: GPL-2.0-only
// v3 radio pipe. One verified local awdld instance. Wintun is opt-in.
#pragma once
#include "airdrop_ip.h"
#include "peer_time.h"
#include "stream_window.h"
struct local_pair { uint8_t frame[2][4096]; size_t len[2]; };
struct bridge {
    struct batch_counts {unsigned batches,subframes,wrapped,wrong_peer,bad_header,bad_length,filtered;} batch;
    struct transfer_window window;
    bool large,wide,managed;
    unsigned rx_format[5],rx_width[4],rx_retry,rx_payload,rx_mcs[16],rx_leg[16],joined;
    uint64_t submitted_total,ip_total;
    HANDLE pipe,log,child;
    unsigned addr,filter,psf,mif,ignored,rx,peers,parsed,invalid,data_seen;
    char line[2048]; size_t used;
    uint8_t address[6];
    struct local_pair *offline;
    HANDLE pinned;
    WINUSB_INTERFACE_HANDLE discovery;
    ULONGLONG last_out,last_peer,cutoff;
    unsigned eligible,sent,confirmed,done,failures,references;
    uint8_t vif;
    bool approved;
    bool service, host_up;
    struct air_counts inbound,outbound;
    unsigned data_delivered,service_sent,delayed;
    unsigned channel;
    HANDLE wintun;
    unsigned unicast_rx, host_drops, data_acked;
    bool pending_unicast;
    struct {uint8_t bytes[1540]; size_t size; ULONGLONG when;} pending[12];
    unsigned head,queued,overflow;
    struct {uint8_t address[6];unsigned count;ULONGLONG heard;struct peer_clock clock;uint64_t rx_us;} recent[16];
    unsigned boundary_skips,peer_ack,peer_tx;
    bool pending_fresh,usb_zlp;
    unsigned uni_sent,uni_confirm,slot_dist[4],slot_ack[4],last_group,lag_max;
    uint64_t lag_total;
    bool precise,home;
    unsigned slot_hist[4],samples,unknown_seq,other_slot,expired,held_limit,off_slot;
    ULONGLONG report_at;
    unsigned slot_wait,slot_ready;
    unsigned known_source,other_source,psf_in,mif_in,no_sync,tail_drop,invalid_action,missing_version,engine_errors;
    uint8_t local[6];
};
static bool apple_action(const uint8_t *f,size_t n) {
    const uint8_t bssid[]={0,0x25,0,0xff,0x94,0x73}, apple[]={0x7f,0,0x17,0xf2,8};
    return n>=40 && f[0]==0xd0 && !memcmp(f+16,bssid,6) && !memcmp(f+24,apple,5) &&
           f[29]==0x10 && (f[30]==0 || f[30]==3);
}
#include "discovery.h"
// Logs from the engine stay in an anonymous pipe. Only retain summary numbers.
static void engine_status(struct bridge *b) {
    DWORD avail;
    while(PeekNamedPipe(b->log,NULL,0,NULL,&avail,NULL) && avail) {
        char chunk[1024];DWORD got;
        if(!ReadFile(b->log,chunk,avail>sizeof(chunk)?sizeof(chunk):avail,&got,NULL)||!got)break;
        for(DWORD j=0;j<got;j++) {
            if(chunk[j]!='\n'){
                if(b->used<sizeof(b->line)-1)b->line[b->used++]=chunk[j];
                continue;
            }
            b->line[b->used]=0;
            if(strstr(b->line,"unhandled frame") || strstr(b->line,"llc: invalid header"))b->engine_errors++;
            if(strstr(b->line,"host interface awdl0, index "))b->host_up=true;
            char *p=strstr(b->line,"peers ");unsigned peers,parsed,data;
            char *uni=strstr(b->line,"unicast rx "),*drops=strstr(b->line,"host drop ");
            char *merge=strstr(b->line," joined)");
            if(merge){
                char *start=merge;
                while(start>b->line && start[-1]>='0' && start[-1]<='9')start--;
                if(start<merge)b->joined=(unsigned)strtoul(start,NULL,10);
            }
            if(uni)sscanf(uni,"unicast rx %u",&b->unicast_rx);
            if(drops)sscanf(drops,"host drop %u",&b->host_drops);
            if(p && sscanf(p,"peers %u | rx action %u, data %u",&peers,&parsed,&data)==3) {
                if(peers>b->peers)b->peers=peers;
                if(parsed>b->parsed)b->parsed=parsed;
                if(data>b->data_seen)b->data_seen=data;
            }
            b->used=0;
        }
    }
}
// On channel 6 a peer can spend much of the time on its 5 GHz channel.
// Wait for recent evidence of its presence, without duplicating TCP packets
// or changing their order. Bound the wait so delayed ACKs don't stall TLS.
static bool wait_for_peer(struct bridge *b,const uint8_t *f){
    if(b->home && b->channel==6 && !(f[4]&1)){
        // The same peer's fresh AWDL RX is a reliable on-channel signal.
        // Never hold because an unrelated device announced a channel change.
        for(unsigned i=0;i<16;i++)
            if(b->recent[i].count && !memcmp(f+4,b->recent[i].address,6))
                return wall_us()-b->recent[i].rx_us>=5500;
        return false;
    }
    if(b->precise)return false; // let OWL choose the slot exactly once
    if(b->channel!=6 || !b->service || (f[4]&1))return false;
    for(unsigned i=0;i<16;i++){
        if(b->recent[i].count && !memcmp(f+4,b->recent[i].address,6))
            return GetTickCount64()-b->recent[i].heard>16;
    }
    return false;
}
static void batch_stats(struct bridge *b){
    if(b->large){
        unsigned peak=0,legacy=0;
        for(unsigned i=0;i<16;i++){
            if(b->rx_mcs[i]>b->rx_mcs[peak])peak=i;
            if(b->rx_leg[i]>b->rx_leg[legacy])legacy=i;
        }
        printf("rx_payload_frames=%u retries=%u formats[legacy,ht,vht,he,unknown]=%u,%u,%u,%u,%u width[20,40,80,other]=%u,%u,%u,%u mcs_mode=%u legacy_code=%u joined=%u\n",
            b->rx_payload,b->rx_retry,b->rx_format[0],b->rx_format[1],b->rx_format[2],b->rx_format[3],b->rx_format[4],
            b->rx_width[0],b->rx_width[1],b->rx_width[2],b->rx_width[3],peak,legacy,b->joined);
    }
    if(b->large)printf("batches=%u parts=%u wrapped=%u mismatch=%u header=%u length=%u filtered=%u\n",
            b->batch.batches,b->batch.subframes,b->batch.wrapped,b->batch.wrong_peer,
            b->batch.bad_header,b->batch.bad_length,b->batch.filtered);
}
static bool drain(struct bridge *b) {
    engine_status(b);
    if(b->large)flow_reap(&b->window,GetTickCount64());
    if(b->home && GetTickCount64()>=b->report_at){
        batch_stats(b);
        b->report_at=GetTickCount64()+(b->large?15000:7000);
        if(b->large)printf("transfer: packets=%llu pending=%u window=%u max=%u lost_cfm=%u stale=%u failures=%u queue_full=%u\n",
            b->ip_total,b->window.used,b->window.limit,b->window.max_used,b->window.missed,b->window.stale,b->failures,b->overflow);
        printf("session: contacts=%u accepted_data=%u tcp_in=%u tcp_out=%u ack=%u/%u slots[6,44,149,other]=%u,%u,%u,%u samples=%u no_seq=%u stale=%u timed_out=%u\n",
               b->peers,b->data_delivered,b->inbound.https,b->outbound.https,b->data_acked,b->uni_sent,
               b->slot_hist[0],b->slot_hist[1],b->slot_hist[2],b->slot_hist[3],b->samples,b->unknown_seq,b->expired,b->held_limit);
    }
    if(b->approved && b->queued && (b->large?flow_ready(&b->window):b->sent==b->confirmed)){
        unsigned j=b->head;
        bool wait=wait_for_peer(b,b->pending[j].bytes);
        uint64_t age=wall_us()-b->pending[j].when;
        if(!wait || age>=(b->home?560000u:60000u)){
            if(wait)b->held_limit++;
            b->lag_total+=age;
            if(age>b->lag_max)b->lag_max=(unsigned)age;
            if(!wait)b->slot_ready++;
            b->head=(j+1)%12;b->queued--;
            if(!discovery_step(b,b->pending[j].bytes,b->pending[j].size))return false;
        }
    }
    for(int budget=0;budget<256;budget++){
        // Leave unsent traffic in the local pipe instead of dropping overflow.
        if(b->large && b->approved && !flow_ready(&b->window))break;
        struct radio_link_header h;
        DWORD avail,sz;
        if(!PeekNamedPipe(b->pipe,&h,sizeof(h),&sz,&avail,NULL))return false;
        if(sz<sizeof(h))return true;
        if(h.reserved || h.length>RADIO_LINK_MAX_PAYLOAD)return false;
        if(avail<sizeof(h)+h.length)return true;
        uint8_t data[8+RADIO_LINK_MAX_PAYLOAD];
        if(!ReadFile(b->pipe,data,8+h.length,&sz,NULL) || sz!=8+h.length)return false;
        const uint8_t *rt=data+8;
        if(h.type==RADIO_LINK_SET_BSSID_FILTER && h.length==6)b->filter++;
        else if(h.type==RADIO_LINK_SET_ADDRESS && h.length==6){
            if(b->service && b->discovery && memcmp(rt,b->local,6))return false;
            memcpy(b->address,rt,6);b->addr++;
        }
        else if(h.type==RADIO_LINK_SET_CHANNEL && h.length==1)b->ignored++;
        else if(h.type==RADIO_LINK_TX && h.length>=8 && rt[0]==0){
            size_t offset=rd16(rt+2);
            if(offset<8 || offset>h.length){b->invalid++;continue;}
            const uint8_t *f=rt+offset;
            if(b->service && b->addr==1 && offset<h.length && (f[0]==8 || f[0]==0x88)){
                size_t length=h.length-offset;
                enum air_kind kind=air_packet(f,&length,b->address,true,&b->outbound);
                bool wait=kind!=NONE && wait_for_peer(b,f);
                if(kind!=NONE && b->approved && (b->queued || (!b->large && b->sent!=b->confirmed) || wait)){
                    if(wait)b->slot_wait++;
                    if(b->queued==12 || length>sizeof(b->pending[0].bytes)){b->overflow++;continue;}
                    unsigned j=(b->head+b->queued++)%12;
                    memcpy(b->pending[j].bytes,f,length);b->pending[j].size=length;
                    b->pending[j].when=wall_us();b->delayed++;continue;
                }
                if(kind!=NONE && !discovery_step(b,f,length))return false;
                continue;
            }
            if(!apple_action(f,h.length-offset)){b->ignored++;continue;}
            if(!b->addr || memcmp(f+10,b->address,6)){b->invalid++;continue;}
            if(b->offline && h.length-offset<=4096) {
                unsigned i=f[30]==3;
                b->offline->len[i]=h.length-offset;
                memcpy(b->offline->frame[i],f,h.length-offset);
            }
            if(f[30]==0)b->psf++; else b->mif++;
            if(!discovery_step(b,f,h.length-offset))return false;
        }else b->invalid++;
    }
    return true;
}
static bool stop_engine(struct bridge *b) {
    b->approved=false;
    if(b->pipe && b->pipe!=INVALID_HANDLE_VALUE) {
        if(b->child)drain(b);
        DisconnectNamedPipe(b->pipe);CloseHandle(b->pipe);
    }
    if(b->child) {
        if(WaitForSingleObject(b->child,b->service?5000:1200)==WAIT_TIMEOUT){
            TerminateProcess(b->child,1); WaitForSingleObject(b->child,1000);
        }
        engine_status(b);CloseHandle(b->child);
    }
    if(b->log)CloseHandle(b->log);
    if(b->pinned)CloseHandle(b->pinned);
    if(b->wintun)CloseHandle(b->wintun);
    if(b->service){
        batch_stats(b);
        if(b->large)printf("large: submitted=%llu ip=%llu peak_inflight=%u missing=%u stale=%u\n",
            b->submitted_total,b->ip_total,b->window.max_used,b->window.missed,b->window.stale);
        printf("AirDrop client connections=%u owner_mismatch=%u timing_advisory=%u fresh_ack=%u/%u\n",opened_flows,rejected_flows,b->off_slot,b->peer_ack,b->peer_tx);
        printf("discovery=%u ip=%u zlp=%u boundary_skips=%u\n",b->sent-b->service_sent,b->service_sent,b->usb_zlp,b->boundary_skips);
        printf("unicast sent=%u confirmed=%u ack=%u queue_avg_us=%llu queue_max_us=%u\n",
               b->uni_sent,b->uni_confirm,b->data_acked,b->lag_total/(b->delayed?b->delayed:1),b->lag_max);
        printf("ACK/submitted by announced channel: 6=%u/%u 44=%u/%u 149=%u/%u other_or_unknown=%u/%u\n",
               b->slot_ack[0],b->slot_dist[0],b->slot_ack[1],b->slot_dist[1],b->slot_ack[2],b->slot_dist[2],b->slot_ack[3],b->slot_dist[3]);
        printf("channel=%u waiting_for_peer=%u ready_in_queue=%u\n",b->channel,b->slot_wait,b->slot_ready);
        ip_report("in",&b->inbound);ip_report("out",&b->outbound);
        printf("host=%u delivered=%u submitted_ip=%u busy=%u engine_data=%u\n",
            b->host_up,b->data_delivered,b->service_sent,b->delayed,b->data_seen);
        printf("unicast_rx=%u host_drops=%u unicast_ack=%u queue_full=%u\n",
            b->unicast_rx,b->host_drops,b->data_acked,b->overflow);
        printf("input psf=%u mif=%u without_sync=%u trailing=%u other_action=%u version_missing=%u known_src=%u other_src=%u owl_errors=%u\n",
            b->psf_in,b->mif_in,b->no_sync,b->tail_drop,b->invalid_action,b->missing_version,b->known_source,b->other_source,b->engine_errors);
    }
    printf("OWL: address=%u filter=%u forwarded=%u engine_rx=%u peak_peers=%u "
           "local_PSF=%u local_MIF=%u other=%u invalid=%u eligible=%u\n",
           b->addr,b->filter,b->rx,b->parsed,b->peers,b->psf,b->mif,b->ignored,b->invalid,b->eligible);
    printf("Discovery: submitted=%u confirmations=%u fw_done=%u failed=%u peer_references=%u\n",
           b->sent,b->confirmed,b->done,b->failures,b->references);
    return b->addr && b->filter && (b->psf+b->mif)>0 && !b->invalid;
}
static bool start_engine(struct bridge *b,unsigned channel) {
    b->pipe=CreateNamedPipeA(RADIO_LINK_PIPE_NAME,PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,262144,262144,0,NULL);
    if(b->pipe==INVALID_HANDLE_VALUE)return false;
    WCHAR exe[MAX_PATH],cmd[400],dir[MAX_PATH];
    DWORD sz=GetEnvironmentVariableW(L"AIC_OWL_DIR",dir,MAX_PATH);
    if(sz<3 || sz>=MAX_PATH-14 || dir[1]!=L':' || dir[2]!=L'\\')return false;
    swprintf(exe,MAX_PATH,L"%ls\\awdld.exe",dir);
    b->pinned=pin_engine(exe);
    if(!b->pinned)return false;
    b->channel=channel;
    if(b->service){
        WCHAR dll[MAX_PATH];swprintf(dll,MAX_PATH,L"%ls\\wintun.dll",dir);
        b->wintun=pin_wintun(dll);
        if(!b->wintun)return false;
    }
    swprintf(cmd,400,L"\"%ls\" %ls -r -c %u",exe,b->service?L"-R":L"-n",channel);
    if(b->service && b->discovery){
        const uint8_t *a=b->local;
        WCHAR setting[6]={0};
        bool mtu=b->large && !b->wide && GetEnvironmentVariableW(L"AIC_MTU",setting,6)==4 &&
            !wcscmp(setting,L"1500");
        swprintf(cmd,400,L"\"%ls\" -R -r %ls -c %u -a %02x:%02x:%02x:%02x:%02x:%02x",
                 exe,b->large?(mtu?L"-s 1 -j 2600 -M 1500":L"-s 1 -j 2600"):L"",channel,a[0],a[1],a[2],a[3],a[4],a[5]);
    }
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    HANDLE output;
    if(!CreatePipe(&b->log,&output,&sa,65536))return false;
    SetHandleInformation(b->log,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW si={.cb=sizeof(si),.dwFlags=STARTF_USESTDHANDLES,
                     .hStdOutput=output,.hStdError=output};
    PROCESS_INFORMATION pi={0};
    BOOL ok=CreateProcessW(exe,cmd,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,dir,&si,&pi);
    CloseHandle(output);
    if(!ok)return false;
    CloseHandle(pi.hThread);b->child=pi.hProcess;
    ULONGLONG deadline=GetTickCount64()+(b->service?5000:2200);
    for(;;) {
        if(ConnectNamedPipe(b->pipe,NULL) || GetLastError()==ERROR_PIPE_CONNECTED)break;
        if(GetTickCount64()>=deadline || WaitForSingleObject(b->child,10)!=WAIT_TIMEOUT)return false;
    }
    ULONG client;
    if(!GetNamedPipeClientProcessId(b->pipe,&client) || client!=pi.dwProcessId)return false;
    struct {struct radio_link_header h;struct radio_link_hello hello;} hello={
        {RADIO_LINK_HELLO,0,8},{RADIO_LINK_VERSION,(uint8_t)channel,b->wide?80:20,{0,0}}};
    DWORD wrote;
    return WriteFile(b->pipe,&hello,sizeof(hello),&wrote,NULL) && wrote==sizeof(hello);
}
#include "receive_batch.h"
static bool send_discovery(struct bridge *b,const uint8_t *f,size_t n) {
    if(b->service && b->addr==1 && b->rx && n && (f[0]==8 || f[0]==0x88)){
        if(b->large && n>=26 && f[0]==0x88 && (f[24]&128))
            return receive_batch(b,f,n,send_discovery);
        enum air_kind kind=air_packet(f,&n,b->address,false,&b->inbound);
        if(kind==NONE)return true;
        bool known=false;
        for(unsigned i=0;i<16;i++)if(b->recent[i].count && !memcmp(b->recent[i].address,f+10,6)){
            known=true;b->recent[i].heard=GetTickCount64();b->last_peer=b->recent[i].heard;
            struct peer_clock *p=&b->recent[i].clock;
            uint64_t now=wall_us();
            b->recent[i].rx_us=now;
            p->data_us=now;
            if(kind==HTTPS && b->home){
                if(!p->sequence)b->unknown_seq++;
                else if(now-p->sequence>3000000)b->expired++;
                else {
                    b->samples++;
                    for(unsigned k=0;k<16;k++)if((k&7)<6){
                        unsigned ch=p->ch[k];
                        b->slot_hist[ch==6?0:ch==44?1:ch==149?2:3]++;
                    }
                }
            }
            break;
        }
        if(known)b->known_source++;else b->other_source++;
        uint8_t frame[1600]={RADIO_LINK_RX,0,0,0,0,0,0,0,0,0,8,0,0,0,0,0};
        put16(frame+4,(unsigned)n+8);memcpy(frame+16,f,n);
        DWORD wrote=0;
        if(!WriteFile(b->pipe,frame,(DWORD)(n+16),&wrote,NULL)||wrote!=n+16)return false;
        b->data_delivered++;
        return true;
    }
    if(!apple_action(f,n) || n>4096){if(n>=40 && f[0]==0xd0 && f[24]==0x7f && f[28]==8)b->invalid_action++;return true;}
    // Only whole AWDL TLVs. Ignore USB padding and trailing FCS.
    size_t end=40;bool version=false,sync=false;
    while(n-end>=3) {
        size_t len=rd16(f+end+1);
        if(len>n-end-3 || (!len && f[end]==0))break;
        version|=f[end]==21 && len>=2;
        sync|=f[end]==4 && len>=2;
        end+=3+len;
    }
    if(!version){b->missing_version++;return true;}
    if(!sync)b->no_sync++;
    if(n-end>7){
        for(size_t j=end;j<n;j++)if(f[j]){b->tail_drop++;return true;}
    }
    if(f[30]==0)b->psf_in++;else b->mif_in++;
    for(unsigned i=0;i<16;i++){
        if(!b->recent[i].count || !memcmp(b->recent[i].address,f+10,6)){
            memcpy(b->recent[i].address,f+10,6);b->recent[i].count++;
            b->recent[i].heard=GetTickCount64();
            b->recent[i].rx_us=wall_us();
            track_peer(&b->recent[i].clock,f,end,b->recent[i].rx_us);break;
        }
    }
    uint8_t buf[4112]={RADIO_LINK_RX,0,0,0,0,0,0,0, 0,0,8,0,0,0,0,0};
    put16(buf+4,(unsigned)(end+8));memcpy(buf+16,f,end);
    DWORD sent;
    if(!WriteFile(b->pipe,buf,(DWORD)(end+16),&sent,NULL) || sent!=end+16)return false;
    if(memcmp(f+10,b->address,6)){
        b->last_peer=GetTickCount64();
        if(referenced(b,f,end))b->references++;
    }
    b->rx++;
    return true;
}
#include "test_ip.h"
static int host_test(void){
    struct bridge b={.service=true};
    bool ok=start_engine(&b,149);
    ULONGLONG until=GetTickCount64()+23000;
    while(ok && GetTickCount64()<until){ok=drain(&b);Sleep(4);}
    return stop_engine(&b) && ok && b.host_up && !b.sent ? 0:11;
}
static int engine_test(void){
    // Real engine twice, in sequence, with independent addresses. No USB open.
    struct local_pair pair={0};
    struct bridge a={.offline=&pair}, b={0};
    bool ok=start_engine(&a,149);
    ULONGLONG until=GetTickCount64()+2600;
    while(ok && GetTickCount64()<until){ok=drain(&a);Sleep(8);}
    if(!stop_engine(&a) || !ok || !pair.len[0] || !pair.len[1] || a.sent)return 7;
    if(!own_announcement(&a,pair.frame[0],pair.len[0]) ||
       !own_announcement(&a,pair.frame[1],pair.len[1]))return 9;
    uint8_t bad[4096];size_t n=pair.len[0];memcpy(bad,pair.frame[0],n);
    const unsigned reject[]={0,4,10,16,24,29,30,40};
    for(size_t i=0;i<sizeof(reject)/sizeof(*reject);i++){
        bad[reject[i]]^=0x80;
        if(own_announcement(&a,bad,n))return 10;
        bad[reject[i]]^=0x80;
    }
    ok=start_engine(&b,149);
    until=GetTickCount64()+2700;
    while(ok && GetTickCount64()<until){
        ok=drain(&b);
        if(ok && b.addr && !b.rx){
            if(!memcmp(a.address,b.address,6)){ok=false;break;}
            for(int i=0;i<2;i++)if(!send_discovery(&b,pair.frame[i],pair.len[i]))ok=false;
            if(ok)ok=test_local_data(&b,a.address);
        }
        Sleep(8);
    }
    bool stopped=stop_engine(&b);
    printf("Local fixture: AWDL IPv6 mDNS data counter=%u, no network interface\n",b.data_seen);
    return stopped && ok && b.rx==2 && b.parsed==2 && b.data_seen==1 && !b.sent ? 0:8;
}
