#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "decode.h"
#include "layout.h"

#define RF_LEARN_US 15000000LL
#define RF_PENDING_US 30000000LL

// Học RF tự nhận cả RAW32 lẫn công tắc cố định EV1527/PT2262.
static int rf_learning=-1,rf_pending=-1;  // button id
static uint8_t rf_pending_kind;
static uint32_t rf_pending_code;
static uint16_t rf_pending_unit;
static uint8_t rf_candidate_kind;
static uint32_t rf_candidate_code;
static uint16_t rf_candidate_unit;
static int64_t rf_deadline,rf_first_at;

static unsigned rf_check(uint32_t code){return (code^(code>>4)^(code>>8))&15;}
static bool rf_raw32_replayable(uint32_t code){
    if(!(code>>12))return false;
    unsigned c=rf_check(code);
    return c==5 || c==8 || c==9 || c==10;
}
static bool rf_fixed_replayable(const Decode *d){
    return (d->protocol==EV1527 || d->protocol==PT2262) &&
        d->bits==24 && d->unit>=125 && d->unit<=1000;
}
static inline bool rf_same_key(uint32_t a,uint32_t b){
    if(!a || !b || rf_check(a)!=rf_check(b))return false;
    return rf_check(a)==0xA ? (a>>7)==(b>>7) : (a>>8)==(b>>8);
}
static uint32_t rf_next_code(uint32_t c,unsigned step){
    if(rf_check(c)==0xA){
        unsigned n1=(c>>4)&15;
        unsigned counter=((n1&7)+step)&7;
        n1=(n1&8)|counter;
        return (c&0xffffff80u)|(n1<<4)|((rf_check(c)^n1^((c>>8)&15))&15);
    }
    unsigned counter=(((c>>4)&15)+step)&15;
    return (c&0xffffff00u)|(counter<<4)|((rf_check(c)^counter^(c>>8))&15);
}

static void rf_cancel_learning(void){
    rf_learning=rf_pending=-1;
    rf_pending_kind=rf_candidate_kind=0;
    rf_pending_code=rf_candidate_code=0;
    rf_pending_unit=rf_candidate_unit=0;
}
static void rf_begin_learning(int btn,int64_t now){
    rf_cancel_learning();
    rf_learning=btn;
    rf_deadline=now+RF_LEARN_US;
    notice="Bấm nút trên remote 433 MHz trong 15 giây.";
}
static void rf_expire_learning(int64_t now){
    if((rf_learning>=0 || rf_pending>=0) && now>=rf_deadline){
        rf_cancel_learning();
        notice="Đã hết thời gian. Chưa lưu thay đổi.";
    }
}
static void rf_set_candidate(uint8_t kind,uint32_t code,uint16_t unit,int64_t now){
    rf_candidate_kind=kind;
    rf_candidate_code=code;
    rf_candidate_unit=unit;
    rf_first_at=now;
}
static void rf_observe(uint8_t kind,uint32_t code,uint16_t unit,int64_t now){
    rf_expire_learning(now);
    if(rf_learning<0)return;
    bool same=rf_candidate_kind==kind && rf_candidate_code==code &&
        (kind==BTN_RAW32 || abs((int)rf_candidate_unit-(int)unit)<=(int)unit/4);
    if(!same){rf_set_candidate(kind,code,unit,now);return;}
    if(now-rf_first_at>300000){rf_set_candidate(kind,code,unit,now);return;}
    if(now-rf_first_at<20000)return;
    rf_pending=rf_learning;
    rf_pending_kind=kind;
    rf_pending_code=code;
    rf_pending_unit=unit;
    rf_learning=-1;
    rf_deadline=now+RF_PENDING_US;
    notice="Đã nhận hai khung khớp. Bấm Lưu nếu đúng nút.";
}
static void observe_rf_raw(uint32_t code,int64_t now){
    if(!rf_raw32_replayable(code))return;
    rf_observe(BTN_RAW32,code,0,now);
}
static void observe_rf_fixed(const Decode *d,int64_t now){
    if(!rf_fixed_replayable(d))return;
    uint8_t kind=d->protocol==EV1527?BTN_EV1527:BTN_PT2262;
    rf_observe(kind,(uint32_t)d->code,(uint16_t)d->unit,now);
}
