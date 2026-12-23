// SPDX-License-Identifier: GPL-2.0-only
// Allow only the isolated AirDrop engine's own link-local client connections.
// Apple receivers advertise dynamic ports. Verify the socket owner on the
// initial SYN and retain only short-lived exact tuples in process memory.
#pragma once
#include <iphlpapi.h>
#include <wincrypt.h>
struct client_flow {
    uint8_t local[16],peer[16];
    unsigned local_port,peer_port;
    ULONGLONG touched;
};
static struct client_flow active[16];
static HANDLE engine_image;
static DWORD engine_pid;
static unsigned opened_flows, rejected_flows;
static bool our_worker(DWORD pid){
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
    if(!process)return false;
    wchar_t path[MAX_PATH],expected[MAX_PATH];
    DWORD length=MAX_PATH;
    DWORD base=GetModuleFileNameW(NULL,expected,MAX_PATH);
    wchar_t *last=base && base<MAX_PATH?wcsrchr(expected,L'\\'):NULL;
    if(!last || last-expected>MAX_PATH-32 ||
        !QueryFullProcessImageNameW(process,0,path,&length)) {CloseHandle(process);return false;}
    CloseHandle(process);
    wcscpy(last+1,L"service\\nekodrop-engine.exe");
    if(_wcsicmp(expected,path))return false;
    if(engine_image)return pid==engine_pid;
    static const BYTE digest[32]={0x85,0x50,0xa3,0xc4,0x7b,0xdf,0x12,0x55,
        0x37,0x89,0x99,0x4a,0xab,0x79,0x8b,0x85,0x11,0xcc,0x10,0xf7,0xd2,0x0a,
        0x2f,0x61,0x28,0x78,0x0d,0x93,0xda,0x36,0xd0,0xd9};
    engine_image=pin_binary(path,digest,22253568);
    if(engine_image)engine_pid=pid;
    return engine_image!=NULL;
}
static bool belongs_to_airdrop(const uint8_t *ip,const uint8_t *tcp){
    DWORD size=0;
    if(GetExtendedTcpTable(NULL,&size,FALSE,AF_INET6,TCP_TABLE_OWNER_PID_CONNECTIONS,0)!=ERROR_INSUFFICIENT_BUFFER ||
       size>16*1024*1024)return false;
    MIB_TCP6TABLE_OWNER_PID *table=malloc(size);
    if(!table)return false;
    bool ok=false;
    if(GetExtendedTcpTable(table,&size,FALSE,AF_INET6,TCP_TABLE_OWNER_PID_CONNECTIONS,0)==NO_ERROR){
        for(DWORD i=0;i<table->dwNumEntries;i++){
            const MIB_TCP6ROW_OWNER_PID *r=&table->table[i];
            if(!memcmp(r->ucLocalAddr,ip+8,16) && !memcmp(r->ucRemoteAddr,ip+24,16) &&
               !memcmp(&r->dwLocalPort,tcp,2) && !memcmp(&r->dwRemotePort,tcp+2,2) &&
               our_worker(r->dwOwningPid)){ok=true;break;}
        }
    }
    free(table);return ok;
}
static bool client_flow_allowed(const uint8_t *ip,const uint8_t *tcp,bool sent){
    const uint8_t *local=ip+(sent?8:24), *peer=ip+(sent?24:8);
    unsigned local_port=be16(tcp+(sent?0:2)), peer_port=be16(tcp+(sent?2:0));
    if(local_port<1024 || peer_port<1024)return false;
    ULONGLONG now=GetTickCount64();
    struct client_flow *oldest=&active[0];
    for(size_t i=0;i<16;i++){
        struct client_flow *f=&active[i];
        if(f->touched && now-f->touched<60000 && f->local_port==local_port &&
           f->peer_port==peer_port && !memcmp(f->local,local,16) && !memcmp(f->peer,peer,16)){
            f->touched=now;return true;
        }
        if(f->touched<oldest->touched)oldest=f;
    }
    if(!sent || (tcp[13]&0x12)!=2)return false;
    if(!belongs_to_airdrop(ip,tcp)){rejected_flows++;return false;}
    memcpy(oldest->local,local,16);memcpy(oldest->peer,peer,16);
    oldest->local_port=local_port;oldest->peer_port=peer_port;oldest->touched=now;
    opened_flows++;
    return true;
}
