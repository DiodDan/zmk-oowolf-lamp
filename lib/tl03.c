#include "tl03.h"
enum { IDLE, TAP, HOLD, SERVICE };
static const uint8_t mask[14]={0xe3,0xb1,0x4b,0xea,0x85,0xbc,0xe5,0x66,0x0d,0xae,0x8c,0x88,0x12,0x69};
static uint8_t reverse(uint8_t v){
    uint8_t r=0;
    for(unsigned i=0;i<8;i++){ r=(r<<1)|(v&1); v>>=1; }
    return r;
}
static void put(tl03_packet *p,unsigned i,unsigned bit){
    p->bytes[i/8]|=(bit&1u)<<(i%8);
}
bool tl03_encode(tl03_profile p,tl03_cmd cmd,uint8_t a,uint8_t b,tl03_packet *out){
    if(!out || cmd<TL03_BRIGHTER || cmd>TL03_UNPAIR) return false;
    bool service=cmd>=TL03_PAIR;
    uint8_t d[14]={0xe7,0x19,0xfa,0x82,0x55,0x83,p.id[0],p.id[1],p.id[2],
        service?0:15,service?(cmd==TL03_PAIR?3:4):cmd,a,b,0};
    for(unsigned i=5;i<13;i++) d[13]+=d[i];
    *out=(tl03_packet){{0x23,0xbc,0x2a}};
    uint16_t crc=0xb5d2;
    for(unsigned i=0;i<14;i++){
        uint8_t v=reverse(d[i])^mask[i];
        for(unsigned j=0;j<8;j++){
            unsigned bit=(v>>(7-j))&1;
            put(out,22+8*i+j,bit);
            crc=(crc<<1)^(((crc>>15)^bit)?0x1021:0);
        }
    }
    crc^=0x814b;
    for(unsigned j=0;j<16;j++)put(out,134+j,crc>>(15-j));
    out->bytes[18]|=0x40; out->bytes[19]=0xfd;
    return true;
}
/* Group start times in microseconds and repeat counts from v9. */
static const uint32_t off_b[]={0,205902,412079,618225,793793,996155,1202271,1408417,1614563,1790131,1992493,2198608,2404755,2583801,2786438,2988892,3194855,3400970,3580017,3782654,3984985,4191132,4397247,4576263,4775116,4981232,5187347,5393463,5572479,5771332,5977448,6183563,6389648,6568665,6767487,6973572,7179688,7385773,7564789,7763611,7969696,8979279,9951630,10947327,11966309};
static const uint8_t reps_b[]={18,18,18,16,17,18,18,18,16,17,18,18,17,17,17,18,18,17,17,17,18,18,17,16,18,18,18,17,16,18,18,18,17,16,18,18,18,17,16,18,52,52,53,55,52};
static const uint32_t offsets[]={0,205688,411682,617645,793060,995239,1201141,1407074,1612976,1788361,1990509,2196442,2402344,2581207,2783630,2985748,4968964,6958313};
static const uint8_t repeats[]={18,18,18,16,17,18,18,18,16,17,18,18,17,17,17,87,87,87};
void tl03_init(tl03_state *s,tl03_profile p,uint8_t seed){
    *s=(tl03_state){.profile=p,.b=seed};
}
void tl03_cancel(tl03_state *s){s->mode=IDLE;}
bool tl03_press(tl03_state *s,tl03_cmd cmd,uint32_t now){
    if(cmd<TL03_BRIGHTER || cmd>TL03_UNPAIR)return false;
    uint32_t gap=now-s->last;
    if(cmd<TL03_PAIR && s->prev && gap<210000)return false;
    s->started=now; s->started_tx=false; s->copies=0; s->cmd=cmd;
    if(cmd>=TL03_PAIR){s->mode=SERVICE;s->group=255;return true;}
    s->group=0;
    s->a=(cmd==s->prev && gap<620000 && s->a<255)?s->a+1:1;
    s->last=now;s->prev=cmd;
    s->mode=cmd==TL03_POWER?TAP:HOLD;
    return tl03_encode(s->profile,cmd,s->a,++s->b,&s->packet);
}
void tl03_release(tl03_state *s,tl03_cmd cmd,uint32_t now){
    if(s->cmd!=cmd)return;
    if(s->mode==SERVICE){tl03_cancel(s);return;}
    if(s->mode==HOLD){
        s->mode=TAP;
        if(s->started_tx){s->started=now;s->copies=0;s->started_tx=false;}
    }
}
static unsigned limit(const tl03_state *s){
    return (s->cmd==TL03_BRIGHTER || s->cmd==TL03_DIMMER)?40:16;
}
bool tl03_active(const tl03_state *s,uint32_t now){
    uint32_t age=now-s->started;
    switch(s->mode){
    case SERVICE:return age<(s->cmd==TL03_PAIR?8300000u:13000000u);
    case HOLD:return age<(limit(s)==40?9000000u:4000000u);
    case TAP:return age<1000000u;
    default:return false;
    }
}
bool tl03_next(tl03_state *s,uint32_t now,tl03_packet *out){
    if(!out)return false;
    if(!tl03_active(s,now)){tl03_cancel(s);return false;}
    uint32_t age=now-s->started,elapsed;
    unsigned cap=55;
    bool dense=false,final=false;
    if(s->mode==SERVICE){
        if(age<300000)return false;
        bool pair=s->cmd==TL03_PAIR;
        const uint32_t *start=pair?offsets:off_b;
        unsigned n=pair?18:45, lead=pair?15:40;
        unsigned idx=0;
        age-=300000;
        while(idx+1<n && age>=start[idx+1])idx++;
        elapsed=age-start[idx];
        if(elapsed>(pair?985000u:650000u))return false;
        dense=idx<lead;
        cap=pair?repeats[idx]:reps_b[idx];
        if(s->group!=idx){
            s->group=idx;s->copies=0;
            tl03_cmd wire=dense?(pair?TL03_POWER:TL03_REAR):s->cmd;
            uint8_t b=pair?4+idx:39+idx;
            tl03_encode(s->profile,wire,1,b,&s->packet);
        }
    }else{
        if(!s->started_tx){
            if(age>350000){tl03_cancel(s);return false;}
            s->first=now;s->started_tx=true;
        }
        elapsed=now-s->first;
        if(s->mode==HOLD){
            unsigned n=limit(s);
            while(s->group+1u<n && elapsed>=off_b[s->group+1u]){
                s->group++;s->copies=0;
                tl03_encode(s->profile,s->cmd,s->a,++s->b,&s->packet);
            }
            elapsed-=off_b[s->group];
            dense=s->group+1u<n;
            if(dense)cap=reps_b[s->group];
        }
        final=!dense;
        if(final && elapsed>680000){tl03_cancel(s);return false;}
    }
    uint32_t due=dense?s->copies*9500u:(s->copies/3)*34330u+(s->copies%3)*3500u;
    if(s->copies>=cap || elapsed<due)return false;
    *out=s->packet;
    if(++s->copies==cap && final)tl03_cancel(s);
    return true;
}
