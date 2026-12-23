// SPDX-License-Identifier: GPL-2.0-only
// Timing telemetry following radiocommon/include/awdl_tx_window.h.
// No addresses, payloads or device names are exported.
#pragma once
struct peer_clock {
    uint64_t sampled,sequence,period,remain,dedicated,data_us;
    unsigned slot;
    uint8_t ch[16];
};
static uint64_t wall_us(void){
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if(!freq.QuadPart)QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return now.QuadPart/freq.QuadPart*1000000ull+
           now.QuadPart%freq.QuadPart*1000000ull/freq.QuadPart;
}
static void track_seq(struct peer_clock *p,const uint8_t *s,size_t n,uint64_t now,bool dedicated){
    if(n<22 || s[0]!=15 || s[2] || (s[1]!=0 && s[1]!=1 && s[1]!=3))return;
    if(s[1] && n<38)return;
    if(!dedicated && p->dedicated && now>=p->dedicated && now-p->dedicated<1000000)return;
    if(dedicated)p->dedicated=now;
    for(int i=0;i<16;i++)p->ch[i]=s[6+i*(s[1]?2:1)+(s[1]==1)];
    p->sequence=now;
}
static void track_peer(struct peer_clock *p,const uint8_t *f,size_t n,uint64_t now) {
    for(size_t i=40;i+3<=n;){
        unsigned len=rd16(f+i+1);
        if(len>n-i-3)return;
        const uint8_t *v=f+i+3;
        if(f[i]==4 && len>=31){
            unsigned aw=rd16(v+5),group=v[27],down=rd16(v+1);
            if(!aw)aw=16;
            if(!group)group=4;
            if(aw>=8 && aw<=64 && group<=8 && down<=aw*group+2){
                p->slot=(rd16(v+29)/group)%16;
                p->period=1024u*aw*group;
                p->remain=down>aw*group?p->period:1024u*down;
                p->sampled=now;
            }
            // OWL sync_params includes both bytes of ap_alignment.
            if(len>=55)track_seq(p,v+33,len-33,now,false);
        }else if(f[i]==18)track_seq(p,v,len,now,true);
        i+=3+len;
    }
}
static unsigned advertised(const struct peer_clock *p,uint64_t now){
    if(!p->sequence || !p->sampled || now<p->sampled || !p->period ||
       now-p->sampled>2000000 || now-p->sequence>3000000)return 0;
    unsigned slot=(p->slot+(now-p->sampled+p->period-p->remain)/p->period)%16;
    return p->ch[slot];
}
// Only hold an already scheduled unicast at a verified off-channel edge.
// A fresh inbound session packet takes priority over predicted timing.
static bool hold_for_slot(const struct peer_clock *p,unsigned channel,uint64_t now){
    if(!p->period || !p->sequence || !p->sampled || now<p->sampled ||
       now-p->sampled>1500000 || now-p->sequence>2200000 ||
       (p->data_us && now>=p->data_us && now-p->data_us<4000))return false;
    unsigned count=0;
    for(int i=0;i<16;i++)count+=p->ch[i]==channel;
    if(!count)return false;
    uint64_t t=now-p->sampled+p->period-p->remain;
    unsigned i=(p->slot+t/p->period)%16;
    uint64_t at=t%p->period;
    if(p->ch[i]!=channel)return true;
    if(p->ch[(i+15)%16]!=channel && at<2500)return true;
    if(p->ch[(i+1)%16]!=channel && at+4000>=p->period)return true;
    return count<=5 && (!p->data_us || now-p->data_us>100000) && at%(p->period/4)>=4500;
}
static bool clock_test(void){
    uint8_t a[74]={0},b[81]={0};
    a[40]=4;a[41]=31;a[44]=10;a[48]=16;a[70]=4;a[72]=60;
    b[40]=18;b[41]=38;b[43]=15;b[44]=3;b[49]=149;b[79]=6;
    struct peer_clock p={0};
    track_peer(&p,a,sizeof(a),1000);
    if(advertised(&p,1000))return false;
    track_peer(&p,b,sizeof(b)-1,1000);
    if(advertised(&p,1000))return false;
    track_peer(&p,b,sizeof(b),1000);
    if(advertised(&p,11239)!=6 || advertised(&p,11240)!=149 || advertised(&p,4000000))return false;
    uint8_t embedded[98]={0};
    memcpy(embedded,a,sizeof(a));embedded[41]=55;
    embedded[76]=15;embedded[79]=3;embedded[80]=embedded[81]=255;
    embedded[82]=6;embedded[97]=44;
    struct peer_clock q={0};
    track_peer(&q,embedded,sizeof(embedded)-1,1000);
    if(q.sequence)return false;
    track_peer(&q,embedded,sizeof(embedded),1000);
    if(advertised(&q,1000)!=44 || advertised(&q,11240)!=6)return false;
    if(!hold_for_slot(&q,6,1000) || hold_for_slot(&q,6,14240) ||
       !hold_for_slot(&q,6,19240) || hold_for_slot(&q,6,4000000))return false;
    q.data_us=19000;
    if(hold_for_slot(&q,6,19240))return false;
    track_peer(&q,b,sizeof(b),20000);
    track_peer(&q,embedded,sizeof(embedded),20100);
    return q.ch[0]==149 && q.ch[15]==6;
}
