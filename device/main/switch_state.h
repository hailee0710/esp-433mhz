#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "decode.h"
#include "fan_state.h"

#define MAX_SWITCHES 8
#define SWITCH_MAGIC 0x53484631u  // "SHF1"

typedef struct {
    uint32_t code;
    uint16_t unit;
    uint8_t protocol;
    uint8_t bits;
    uint8_t used;
    uint8_t reserved[3];
} SwitchCode;

typedef struct {
    uint32_t magic;
    SwitchCode slots[MAX_SWITCHES];
} Switches;

static Switches switches={.magic=SWITCH_MAGIC};
static int sw_learning=-1,sw_pending=-1;
static uint32_t sw_candidate,sw_pending_code;
static int sw_candidate_protocol,sw_pending_protocol;
static int sw_candidate_bits,sw_pending_bits;
static int sw_candidate_unit,sw_pending_unit;
static int64_t sw_deadline,sw_first_at;

static void cancel_switch_learning(void){
    sw_learning=sw_pending=-1;
    sw_candidate=sw_pending_code=0;
    sw_candidate_protocol=sw_pending_protocol=0;
    sw_candidate_bits=sw_pending_bits=0;
    sw_candidate_unit=sw_pending_unit=0;
}
static bool valid_switches(const Switches *s){
    if(s->magic!=SWITCH_MAGIC)return false;
    for(int i=0;i<MAX_SWITCHES;i++){
        const SwitchCode *c=&s->slots[i];
        if(!c->used)continue;
        if((c->protocol!=EV1527 && c->protocol!=PT2262) || c->bits!=24 ||
           c->unit<125 || c->unit>1000)return false;
        for(int j=0;j<i;j++)
            if(s->slots[j].used && s->slots[j].protocol==c->protocol &&
               s->slots[j].code==c->code)return false;
    }
    return true;
}
// decode.h phân loại mã 24 bit theo heuristic, nên nhãn EV1527/PT2262 chỉ
// quyết định vị trí sync khi phát; cùng một mã vẫn phát được ở cả hai nhánh.
static bool switch_replayable(const Decode *d){
    return (d->protocol==EV1527 || d->protocol==PT2262) &&
        d->bits==24 && d->unit>=125 && d->unit<=1000;
}
static bool switch_exists(const Decode *d,int except){
    for(int i=0;i<MAX_SWITCHES;i++)
        if(i!=except && switches.slots[i].used &&
           switches.slots[i].protocol==d->protocol &&
           switches.slots[i].code==(uint32_t)d->code)return true;
    return false;
}
static unsigned switch_mask(void){
    unsigned mask=0;
    for(int i=0;i<MAX_SWITCHES;i++)if(switches.slots[i].used)mask|=1u<<i;
    return mask;
}
static void begin_switch_learning(int slot,int64_t now){
    if(slot<0 || slot>=MAX_SWITCHES)return;
    cancel_switch_learning();
    sw_learning=slot;
    sw_deadline=now+15000000;
    notice="Bấm nút trên remote công tắc trong 15 giây.";
}
static void expire_switch_learning(int64_t now){
    if((sw_learning>=0 || sw_pending>=0) && now>=sw_deadline){
        cancel_switch_learning();
        notice="Đã hết thời gian. Chưa lưu thay đổi.";
    }
}
static void set_switch_candidate(const Decode *d,int64_t now){
    sw_candidate=(uint32_t)d->code;
    sw_candidate_protocol=d->protocol;
    sw_candidate_bits=d->bits;
    sw_candidate_unit=d->unit;
    sw_first_at=now;
}
static void observe_switch_code(const Decode *d,int64_t now){
    expire_switch_learning(now);
    if(sw_learning<0 || !switch_replayable(d))return;
    if(switch_exists(d,sw_learning)){
        notice="Nút này đã được học ở mục khác.";
        return;
    }
    if(sw_candidate!=d->code || sw_candidate_protocol!=(int)d->protocol ||
       sw_candidate_bits!=(int)d->bits || abs(sw_candidate_unit-(int)d->unit)>(int)d->unit/4){
        set_switch_candidate(d,now);
        return;
    }
    if(now-sw_first_at>300000){set_switch_candidate(d,now);return;}
    if(now-sw_first_at<20000)return;
    sw_pending=sw_learning;
    sw_pending_code=(uint32_t)d->code;
    sw_pending_protocol=d->protocol;
    sw_pending_bits=d->bits;
    sw_pending_unit=d->unit;
    sw_learning=-1;
    sw_deadline=now+30000000;
    notice="Đã nhận hai khung khớp. Bấm Lưu nếu đúng nút.";
}
