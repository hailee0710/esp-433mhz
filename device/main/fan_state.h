#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
typedef struct {
    uint32_t magic;
    uint32_t codes[18];
    char names[2][49];
} Profiles;
#define MAGIC 0x56465031u
static Profiles profiles={.magic=MAGIC,.names={"Quạt 1","Quạt 2"}};
typedef struct {
    int speed,light,requested;
    uint32_t last_rx;
    int64_t last_rx_us;
    const char *source;
} FanState;
#define EMPTY_STATE {.speed=-1,.light=-1,.requested=-1,.source="unknown"}
static FanState fan_states[2]={EMPTY_STATE,EMPTY_STATE};
static int learning=-1,pending_slot=-1;
static int64_t deadline,first_at;
static uint32_t candidate,pending_code;
static const char *notice="Chọn nút để bắt đầu học.";
static unsigned check(uint32_t code){return (code^(code>>4)^(code>>8))&15;}
static bool key5(uint32_t code){return check(code)==0xA;}
static bool same_key(uint32_t a,uint32_t b){
    if(!a || !b || check(a)!=check(b))return false;
    // Checksum 0xA remotes encode 5 button bits (11..7) and a 3-bit counter.
    return key5(a) ? (a>>7)==(b>>7) : (a>>8)==(b>>8);
}
static bool valid_profiles(const Profiles *p){
    if(p->magic!=MAGIC)return false;
    for(int f=0;f<2;f++){
        const char *s=p->names[f];
        if(!s[0]||!memchr(s,0,49))return false;
        for(;*s;s++)if((unsigned char)*s<32 || *s=='"' || *s=='\\')return false;
        unsigned addr=0;
        for(int i=f*9;i<f*9+9;i++){
            uint32_t c=p->codes[i];
            if(!c)continue;
            if(!(c>>12) || (check(c)!=5 && check(c)!=8 && check(c)!=9 && check(c)!=10))return false;
            if(addr && addr!=(c>>12))return false;
            addr=c>>12;
            for(int j=0;j<i;j++){
                uint32_t b=p->codes[j];
                if(same_key(b,c) || (j/9!=f && (b>>12)==addr))return false;
            }
        }
    }
    return true;
}
static void cancel_learning(void){
    learning=pending_slot=-1;
    candidate=pending_code=0;
}
static void begin_learning(int slot,int64_t now){
    cancel_learning();
    learning=slot;deadline=now+15000000;
    notice="Bấm một nút trên remote trong 15 giây.";
}
static void expire_learning(int64_t now){
    if((learning>=0||pending_slot>=0)&&now>=deadline){
        cancel_learning();notice="Đã hết thời gian. Chưa lưu thay đổi.";
    }
}
static void observe_fan_code(uint32_t code,bool remote,int64_t now){
    expire_learning(now);
    if(remote && learning>=0){
        if(candidate!=code || now-first_at>300000){
            candidate=code;first_at=now;return;
        }
        if(now-first_at<20000)return;
        Profiles temp=profiles;
        temp.codes[learning]=code;
        if(!valid_profiles(&temp)){
            notice="Trùng nút hoặc sai remote. Hãy chọn đúng quạt.";return;
        }
        pending_slot=learning;pending_code=code;learning=-1;deadline=now+30000000;
        notice="Đã nhận hai khung khớp. Bấm Lưu nếu đúng nút.";
        return;
    }
    for(int i=0;i<18;i++){
        if(!same_key(profiles.codes[i],code))continue;
        FanState *s=&fan_states[i/9];
        int k=i%9;
        if(remote && s->last_rx==code && now-s->last_rx_us<350000){
            s->last_rx_us=now;return;
        }
        if(k!=8){
            s->speed=remote?(k==7?0:k):-1;
            s->requested=remote?-1:(k==7?0:k);
        }
        if(k==7)s->light=remote?0:-1;
        if(k==8)s->light=remote && s->light>=0?!s->light:-1;
        if(remote){s->last_rx=code;s->last_rx_us=now;}
        s->source=remote?"remote":"tx_unconfirmed";return;
    }
}
static uint32_t next_code(uint32_t c,unsigned step){
    if(key5(c)){
        unsigned n1=(c>>4)&15;
        unsigned counter=((n1&7)+step)&7;
        n1=(n1&8)|counter;
        return (c&0xffffff80u)|(n1<<4)|((check(c)^n1^((c>>8)&15))&15);
    }
    unsigned counter=(((c>>4)&15)+step)&15;
    return (c&0xffffff00u)|(counter<<4)|((check(c)^counter^(c>>8))&15);
}
