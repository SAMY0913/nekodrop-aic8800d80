// SPDX-License-Identifier: GPL-2.0-only
// A deterministic AWDL mDNS question for a second *local* OWL process.
// This unit-test fixture has no USB path and is never sent on a network.
#pragma once
static uint16_t check_words(const uint8_t *p,size_t len,unsigned acc){
    while(len>=2){acc+=(unsigned)p[0]*256+p[1];p+=2;len-=2;}
    if(len)acc+=(unsigned)p[0]*256;
    while(acc>>16)acc=(acc&65535u)+(acc>>16);
    return (uint16_t)~acc;
}
static bool test_local_data(struct bridge *b,const uint8_t *src){
    if(b->discovery || b->approved || b->rx!=2)return false;
    static const uint8_t question[]={
        0,0,0,0,0,1,0,0,0,0,0,0,
        8,'_','a','i','r','d','r','o','p',4,'_','t','c','p',5,'l','o','c','a','l',0,
        0,12,0,1
    };
    uint8_t msg[16+40+48+sizeof(question)]={
        RADIO_LINK_RX,0,0,0,0,0,0,0, 0,0,8,0,0,0,0,0,
        8,0,0,0,0x33,0x33,0,0,0,0xfb, 0,0,0,0,0,0,
        0,0x25,0,0xff,0x94,0x73,0x20,0,
        0xaa,0xaa,3,0,0x17,0xf2,8,0, 3,4,1,0,0,0,0x86,0xdd
    };
    put16(msg+4,sizeof(msg)-8);
    memcpy(msg+26,src,6);
    uint8_t *ip=msg+56,*udp=ip+40;
    ip[0]=0x60;ip[5]=8+sizeof(question);ip[6]=17;ip[7]=255;
    ip[8]=0xfe;ip[9]=0x80;
    memcpy(ip+16,src,3);ip[16]^=2;ip[19]=0xff;ip[20]=0xfe;memcpy(ip+21,src+3,3);
    ip[24]=0xff;ip[25]=2;ip[39]=0xfb;
    udp[0]=udp[2]=0x14;udp[1]=udp[3]=0xe9;udp[5]=ip[5];
    memcpy(udp+8,question,sizeof(question));
    uint16_t cs=check_words(ip+8,32+ip[5],17+ip[5]);
    if(!cs)cs=65535;
    udp[6]=(uint8_t)(cs>>8);udp[7]=(uint8_t)cs;
    if(check_words(ip+8,32+ip[5],17+ip[5]))return false;
    struct air_counts counted={0};
    size_t len=sizeof(msg)-16;
    if(air_packet(msg+16,&len,src,true,&counted)!=MDNS ||
       air_packet(msg+16,&len,b->address,false,&counted)!=MDNS ||
       air_packet(msg+16,&len,b->address,true,&counted)!=NONE)return false;
    for(size_t i=0;i<len;i++){
        size_t cut=i;
        if(air_packet(msg+16,&cut,src,true,&counted)!=NONE)return false;
    }
    udp[3]^=1;
    if(air_packet(msg+16,&len,src,true,&counted)!=NONE)return false;
    udp[3]^=1;
    udp[21]^=1;
    if(air_packet(msg+16,&len,src,true,&counted)!=NONE)return false;
    udp[21]^=1;
    DWORD wrote=0;
    return WriteFile(b->pipe,msg,sizeof(msg),&wrote,NULL) && wrote==sizeof(msg);
}
