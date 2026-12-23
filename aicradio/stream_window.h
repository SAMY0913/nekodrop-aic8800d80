// SPDX-License-Identifier: GPL-2.0-only
// Flow control for the pinned AirDrop process. Packet counters are diagnostic;
// the device completion ID wraps independently at 2^30 (USB host ABI).
#pragma once
enum { FLOW_SLOTS=16, FLOW_LIMIT=8 };
#define FLOW_MASK UINT32_C(0x3fffffff)
struct transfer_ticket {
    uint32_t id;
    uint64_t since;
    unsigned group;
    bool active,unicast,fresh;
};
struct transfer_window {
    struct transfer_ticket slot[FLOW_SLOTS];
    uint32_t next;
    unsigned used,limit,healthy,stale,missed,max_used;
};
static uint32_t ticket_id(uint64_t submitted){return (uint32_t)(submitted&FLOW_MASK);}
static bool flow_ready(const struct transfer_window *w){
    return w->used<w->limit && !w->slot[w->next%FLOW_SLOTS].active;
}
static void flow_add(struct transfer_window *w,uint64_t now,bool uni,bool fresh,unsigned group){
    w->slot[w->next%FLOW_SLOTS]=(struct transfer_ticket){w->next,now,group,true,uni,fresh};
    w->next=(w->next+1)&FLOW_MASK;
    if(++w->used>w->max_used)w->max_used=w->used;
}
static bool flow_take(struct transfer_window *w,uint32_t id,struct transfer_ticket *ticket){
    struct transfer_ticket *s=&w->slot[id%FLOW_SLOTS];
    if(!s->active || s->id!=id){w->stale++;return false;}
    *ticket=*s;s->active=false;w->used--;return true;
}
static void flow_result(struct transfer_window *w,bool delivered){
    if(!delivered){
        w->healthy=0;w->limit=(w->limit+1)/2;
    }else if(++w->healthy>=24){
        w->healthy=0;if(w->limit<FLOW_LIMIT)w->limit++;
    }
}
static void flow_reap(struct transfer_window *w,uint64_t now){
    if(!w->used)return;
    for(unsigned i=0;i<FLOW_SLOTS;i++){
        struct transfer_ticket *s=&w->slot[i];
        if(s->active && now-s->since>1500){
            s->active=false;w->used--;w->missed++;
            flow_result(w,false);
        }
    }
}
static bool flow_test(void){
    struct transfer_window w={.next=FLOW_MASK-1,.limit=3};
    struct transfer_ticket t;
    flow_add(&w,101,true,false,1);flow_add(&w,102,true,true,2);flow_add(&w,103,false,false,3);
    if(flow_ready(&w)||w.next!=1 || flow_take(&w,16,&t))return false;
    if(!flow_take(&w,0,&t)||t.unicast || !flow_take(&w,FLOW_MASK,&t)||t.group!=2)return false;
    if(flow_take(&w,0,&t)||w.used!=1)return false;
    flow_reap(&w,1700);
    if(w.used||w.missed!=1||!flow_ready(&w))return false;
    for(unsigned i=0;i<2500000;i++){
        if(!flow_ready(&w) || w.next!=ticket_id((uint64_t)i+1))return false;
        flow_add(&w,i,true,false,0);
        if(!flow_take(&w,i+1,&t))return false;
        flow_result(&w,true);
    }
    return w.limit==FLOW_LIMIT && !w.used;
}
