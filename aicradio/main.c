// SPDX-License-Identifier: GPL-2.0-only
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <setupapi.h>
#include <winusb.h>
#include <stdio.h>
#include <inttypes.h>
#include "wire.h"

static const GUID lab_guid={0x9204557f,0x0a37,0x435e,{0xb2,0x1a,0x46,0xd1,0x39,0xf8,0x9f,0x12}};
static const wchar_t match[]=L"USB\\VID_368B&PID_8D81&REV_0100&MI_02";
enum { MSG_OUT=2, BUS_IN=0x81 };
struct transport { HANDLE file; WINUSB_INTERFACE_HANDLE usb; };

static HANDLE find_wifi(void) {
    HDEVINFO devices=SetupDiGetClassDevsW(&lab_guid,NULL,NULL,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(devices==INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;
    HANDLE result=INVALID_HANDLE_VALUE;
    SP_DEVICE_INTERFACE_DATA intf={.cbSize=sizeof(intf)};
    SP_DEVINFO_DATA di={.cbSize=sizeof(di)};
    union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; BYTE buf[2048]; } path;
    path.d.cbSize=sizeof(path.d);
    WCHAR hw[1024]={0},svc[128]={0};
    DWORD type;
    if (!SetupDiEnumDeviceInterfaces(devices,NULL,&lab_guid,0,&intf) ||
        !SetupDiGetDeviceInterfaceDetailW(devices,&intf,&path.d,sizeof(path),NULL,&di) ||
        !SetupDiGetDeviceRegistryPropertyW(devices,&di,SPDRP_HARDWAREID,&type,(BYTE *)hw,sizeof(hw)-2,NULL) ||
        type!=REG_MULTI_SZ || _wcsicmp(hw,match) ||
        !SetupDiGetDeviceRegistryPropertyW(devices,&di,SPDRP_SERVICE,&type,(BYTE *)svc,sizeof(svc)-2,NULL) ||
        type!=REG_SZ || _wcsicmp(svc,L"WinUSB") ||
        SetupDiEnumDeviceInterfaces(devices,NULL,&lab_guid,1,&intf) || GetLastError()!=ERROR_NO_MORE_ITEMS) {
        fprintf(stderr,"No unique lab WinUSB interface for 368B:8D81 REV_0100 MI_02.\n");
    } else {
        result=CreateFileW(path.d.DevicePath,GENERIC_READ|GENERIC_WRITE,
            FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,NULL);
        if(result==INVALID_HANDLE_VALUE) fprintf(stderr,"CreateFile failed %lu\n",GetLastError());
    }
    SetupDiDestroyDeviceInfoList(devices);
    return result;
}
static bool identify(struct transport *t) {
    USB_DEVICE_DESCRIPTOR d={0};
    USB_INTERFACE_DESCRIPTOR i={0};
    ULONG n=0;
    if(!WinUsb_GetDescriptor(t->usb,USB_DEVICE_DESCRIPTOR_TYPE,0,0,(PUCHAR)&d,sizeof(d),&n) ||
       n!=sizeof(d) || d.idVendor!=0x368b || d.idProduct!=0x8d81 || d.bcdDevice!=0x100 ||
       !WinUsb_QueryInterfaceSettings(t->usb,0,&i) || i.bInterfaceNumber!=2 ||
       i.bAlternateSetting || i.bNumEndpoints!=3 || i.bInterfaceClass!=255 ||
       i.bInterfaceSubClass!=255 || i.bInterfaceProtocol!=255) return false;
    const UCHAR endpoints[]={0x01,BUS_IN,MSG_OUT};
    for (UCHAR k=0;k<3;k++) {
        WINUSB_PIPE_INFORMATION p;
        if(!WinUsb_QueryPipe(t->usb,0,k,&p) || p.PipeType!=UsbdPipeTypeBulk ||
           p.PipeId!=endpoints[k] || p.MaximumPacketSize!=512) return false;
    }
    ULONG timeout=450;
    return WinUsb_SetPipePolicy(t->usb,BUS_IN,PIPE_TRANSFER_TIMEOUT,sizeof(timeout),&timeout) &&
           WinUsb_SetPipePolicy(t->usb,MSG_OUT,PIPE_TRANSFER_TIMEOUT,sizeof(timeout),&timeout);
}
static bool probe(struct transport *t,struct fw_info *out) {
    ULONG n=0;
    if(!WinUsb_WritePipe(t->usb,MSG_OUT,(PUCHAR)version_req,sizeof(version_req),&n,NULL)
       || n!=sizeof(version_req)) {
        fprintf(stderr,"MM_VERSION_REQ failed %lu\n",GetLastError()); return false;
    }
    ULONGLONG until=GetTickCount64()+2200;
    while(GetTickCount64()<until) {
        uint8_t b[32768]; n=0;
        if(!WinUsb_ReadPipe(t->usb,BUS_IN,b,sizeof(b),&n,NULL)) {
            DWORD e=GetLastError();
            if(e==ERROR_SEM_TIMEOUT || e==ERROR_TIMEOUT) continue;
            fprintf(stderr,"version read error %lu\n",e); return false;
        }
        const uint8_t *p=b; size_t left=n;
        struct record r;
        int state;
        while((state=next_record(&p,&left,&r))==1) {
            if(version_reply(r,out)) return true;
            if(r.control && r.len>=16 && (r.p[2]&0x7f)==0x11)
                printf("control: bytes=%zu id=%u dest=%u src=%u params=%u\n",
                       r.len,rd16(r.p+4),rd16(r.p+6),rd16(r.p+8),rd16(r.p+10));
        }
        if(state<0) fprintf(stderr,"incomplete record (%zu of %lu bytes)\n",left,n);
    }
    fprintf(stderr,"MM_VERSION_CFM timeout\n"); return false;
}
#include "listen.h"
#define CHECK(expr) do { if(!(expr)) {fprintf(stderr,"self-test line %d failed: %s\n",__LINE__,#expr);return 1;} } while(0)
static bool test_part(struct bridge *b,const uint8_t *f,size_t n){
    if(n!=80 || f[0]!=8 || f[24]!=0xaa || f[27] || f[29]!=0xf2 || f[1])return false;
    b->data_delivered++;
    return true;
}
static int self_test(void) {
    struct bridge trial={.address={2}};
    uint8_t batch[182]={0x88,0x80,[4]=2,[10]=4,[16]=0,0x25,0,0xff,0x94,0x73,[24]=0x80};
    const uint8_t sig[]={0xaa,0xaa,3,0,0x17,0xf2,8,0,3,4};
    memcpy(batch+30,batch+4,12);batch[43]=56;memcpy(batch+44,sig,10);
    memcpy(batch+102,batch+4,12);batch[115]=64;
    batch[116]=batch[117]=0xaa;batch[118]=3;batch[123]=56;memcpy(batch+124,sig,10);
    CHECK(receive_batch(&trial,batch,sizeof(batch),test_part));
    CHECK(trial.data_delivered==2 && trial.batch.wrapped==1);
    batch[30]=8;batch[115]=255;
    CHECK(receive_batch(&trial,batch,sizeof(batch),test_part));
    CHECK(trial.data_delivered==2 && trial.batch.wrong_peer==1 && trial.batch.bad_length==1);
    for(size_t i=0;i<sizeof(batch);i++)CHECK(receive_batch(&trial,batch,i,test_part));
    CHECK(trial.data_delivered==2);
    CHECK(clock_test());
    CHECK(flow_test());
    CHECK(budget_ok(true,true,2048,1333,HTTPS));
    CHECK(budget_ok(true,true,2048,1333,NONE));
    CHECK(!budget_ok(true,true,3381,1333,NONE));
    CHECK(budget_ok(true,true,3381,1333,HTTPS));
    CHECK(!budget_ok(true,true,65535,64560,HTTPS));
    CHECK(!budget_ok(true,false,2048,1333,HTTPS));
    CHECK(!budget_ok(false,false,48,0,NONE));
    uint8_t sample[44]={40,0,0x11,0,5,0,100,0,0,0,28,0,0x2a,0xde,0xde,0xad,1,1,9,6};
    sample[42]=4;
    struct fw_info v;
    struct record r;
    const uint8_t *p=sample; size_t left=sizeof(sample);
    CHECK(next_record(&p,&left,&r)==1 && !left && version_reply(r,&v));
    CHECK(v.lmac==0x06090101 && v.vifs==4);
    for(size_t n=1;n<sizeof(sample);n++){
        p=sample; left=n; CHECK(next_record(&p,&left,&r)<0);
    }
    sample[10]=29; CHECK(!version_reply(r,&v)); sample[10]=28;
    sample[4]=4; CHECK(!version_reply(r,&v)); sample[4]=5;
    sample[6]=0xf5; sample[7]=0x7c; sample[8]=0x51; sample[9]=0x28;
    CHECK(version_reply(r,&v) && v.lmac==0x06090101);
    uint8_t bundle[64+44+4]={4};
    memcpy(bundle+64,sample,44); p=bundle; left=sizeof(bundle);
    CHECK(next_record(&p,&left,&r)==1 && !r.control && !version_reply(r,&v));
    CHECK(next_record(&p,&left,&r)==1 && version_reply(r,&v));
    CHECK(next_record(&p,&left,&r)==0 && left==0);
    uint8_t air[RX_PREFIX+45]={45,[48]=0x80,[RX_PREFIX]=0xd0,[RX_PREFIX+24]=0x7f,
        0,0x17,0xf2,8,[RX_PREFIX+40]=21,2,0,1,2};
    p=air;left=sizeof(air);
    CHECK(next_record(&p,&left,&r)==1);
    struct stats s={0};
    count_apple(r,&s);
    CHECK(s.versioned==1 && s.action==1);
    air[RX_PREFIX+41]=3;count_apple(r,&s);
    air[RX_PREFIX+25]=1;count_apple(r,&s);
    CHECK(s.versioned==1 && s.action==2 && s.records==3);
    puts("PASS: AIC USB framing, LMAC version, truncation, dummy fields, aggregation, padding");
    return 0;
}
int main(int argc, char **argv) {
    if(argc==2 && !strcmp(argv[1],"--self-test")) return self_test();
    setvbuf(stdout,NULL,_IONBF,0);
    if(argc==2 && !strcmp(argv[1],"--engine-test"))return engine_test();
    if(argc==2 && !strcmp(argv[1],"--host-test"))return host_test();
    wide_mode=argc==2 && !strcmp(argv[1],"--cn-wide149");
    large_mode=wide_mode || (argc==2 && !strcmp(argv[1],"--cn-phone149"));
    char managed[3]={0};
    managed_mode=argc==2 && (large_mode || !strcmp(argv[1],"--cn-home6")) &&
        GetEnvironmentVariableA("AIC_CUSTOM_SESSION",managed,sizeof(managed))==1 && managed[0]=='1';
    if(large_mode || managed_mode){
        char id[24]={0};
        if(!GetEnvironmentVariableA("AIC_LAUNCH_PID",id,sizeof(id)))return 12;
        controller=OpenProcess(SYNCHRONIZE,FALSE,(DWORD)strtoul(id,NULL,10));
        if(!controller || WaitForSingleObject(controller,0)!=WAIT_TIMEOUT)return 12;
        if(!managed_mode)SetThreadExecutionState(ES_CONTINUOUS|ES_SYSTEM_REQUIRED);
    }
    home_timing=large_mode || (argc==2 && (!strcmp(argv[1],"--cn-home6") || !strcmp(argv[1],"--cn-home149")));
    pad_timing=home_timing || (argc==2 && !strcmp(argv[1],"--cn-pad6"));
    unsigned service=argc==2 && (large_mode || !strcmp(argv[1],"--cn-service149") || !strcmp(argv[1],"--cn-home149")) ? 149 :
        (pad_timing || (argc==2 && !strcmp(argv[1],"--cn-service6"))) ? 6 : 0;
    bool cn=service || (argc==2 && !strcmp(argv[1],"--cn-discovery"));
    bool engine=cn || (argc==2 && !strcmp(argv[1],"--engine-rx"));
    bool phone=argc==2 && !strcmp(argv[1],"--apple-rx");
    bool tune=engine || phone || (argc==2 && !strcmp(argv[1],"--channels"));
    if(argc!=2 || (!tune && strcmp(argv[1],"--probe"))) {
        fprintf(stderr,"Usage: nekodrop-radio-aic --self-test | --probe | --channels | --apple-rx | --engine-test | --engine-rx\n"); return 2;
    }
    struct transport t={find_wifi(),NULL};
    if(t.file==INVALID_HANDLE_VALUE) return 3;
    int rc=4;
    if(WinUsb_Initialize(t.file,&t.usb)){
        if(identify(&t)){
            puts("USB verified 368B:8D81 REV_0100 MI_02; bulk 01/81/02");
            struct fw_info v={0};
            bool version_ok=probe(&t,&v);
            if(!version_ok){
                // After an idle period the USB function can wake up late.
                // Retry only the read-only version command on the same handle.
                Sleep(250);
                version_ok=probe(&t,&v);
            }
            if(version_ok){
                printf("MM_VERSION_CFM lmac=%08" PRIx32 " mac=%08" PRIx32 ":%08" PRIx32
                    " phy=%08" PRIx32 ":%08" PRIx32 " features=%08" PRIx32 " stations=%u vifs=%u\n",
                    v.lmac,v.mac1,v.mac2,v.phy1,v.phy2,v.features,v.stations,v.vifs);
                rc=tune && !channels(&t,&v,phone,engine,cn,service)?6:0;
            }else rc=5;
        } else fprintf(stderr,"interface verification failed %lu\n",GetLastError());
        WinUsb_Free(t.usb);
    }else fprintf(stderr,"WinUsb_Initialize failed %lu\n",GetLastError());
    CloseHandle(t.file);
    if(engine_image)CloseHandle(engine_image);
    if(controller){CloseHandle(controller);SetThreadExecutionState(ES_CONTINUOUS);}
    return rc;
}
