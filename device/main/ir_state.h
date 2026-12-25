#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "fan_state.h"

#define IR_SLOTS 32
#define IR_MAX_PULSES 1024
#define IR_NAME_LEN 33  // 32 UTF-8 bytes + NUL
#define IR_MAGIC 0x49524631u  // "IRF1"
#define IR_MIN_PULSES 6
#define IR_MIN_TOTAL_US 1000
#define IR_MIN_PULSE_US 100
#define IR_MAX_PULSE_US 200000
#define IR_MAX_TOTAL_US 2000000
#define IR_LEARN_US 15000000LL
#define IR_PENDING_US 30000000LL
#define IR_SEGMENT_GAP_US 12000
#define IR_MAX_SEGMENTS 512

typedef struct {
    uint16_t n;
    uint8_t used;
    char name[IR_NAME_LEN];
} IrSlotInfo;

typedef struct {
    uint32_t magic;
    IrSlotInfo slots[IR_SLOTS];
} IrSlots;

typedef struct {
    uint16_t n;
    uint32_t us[IR_MAX_PULSES];
} IrFrame;

static IrSlots ir_slots = {.magic=IR_MAGIC};
static IrFrame ir_frame;
static int ir_learning=-1, ir_pending=-1;
static int64_t ir_deadline;

static bool valid_ir_name(const char *s){
    size_t len=strlen(s);
    if(len>=IR_NAME_LEN)return false;
    for(;*s;s++){
        unsigned char c=(unsigned char)*s;
        if(c<32 || c==127 || c=='"' || c=='\\')return false;
    }
    return true;
}
static bool set_ir_name(IrSlots *s,int slot,const char *name){
    if(slot<0 || slot>=IR_SLOTS || !s->slots[slot].used || !name[0] ||
       !valid_ir_name(name))return false;
    memset(s->slots[slot].name,0,IR_NAME_LEN);
    strncpy(s->slots[slot].name,name,IR_NAME_LEN-1);
    return true;
}
static bool valid_ir_frame(const IrFrame *f){
    if(f->n<IR_MIN_PULSES || f->n>IR_MAX_PULSES)return false;
    uint32_t total=0;
    for(uint16_t i=0;i<f->n;i++){
        if(f->us[i]<IR_MIN_PULSE_US || f->us[i]>IR_MAX_PULSE_US)return false;
        total+=f->us[i];
        if(total>IR_MAX_TOTAL_US)return false;
    }
    return total>=IR_MIN_TOTAL_US;
}
static bool valid_ir_slots(const IrSlots *s){
    if(s->magic!=IR_MAGIC)return false;
    for(int i=0;i<IR_SLOTS;i++){
        const IrSlotInfo *slot=&s->slots[i];
        if(!slot->used)continue;
        if(slot->n<IR_MIN_PULSES || slot->n>IR_MAX_PULSES)return false;
        if(!memchr(slot->name,0,IR_NAME_LEN) || !valid_ir_name(slot->name))return false;
    }
    return true;
}
static uint32_t ir_mask(void){
    uint32_t mask=0;
    for(int i=0;i<IR_SLOTS;i++)if(ir_slots.slots[i].used)mask|=1u<<i;
    return mask;
}
static void cancel_ir_learning(void){
    ir_learning=ir_pending=-1;
    ir_frame.n=0;
}
static void begin_ir_learning(int slot,int64_t now){
    if(slot<0 || slot>=IR_SLOTS)return;
    cancel_ir_learning();
    ir_learning=slot;
    ir_deadline=now+IR_LEARN_US;
    notice="Bấm một lần rồi buông nút trên remote IR trong 15 giây.";
}
static void expire_ir_learning(int64_t now){
    if((ir_learning>=0 || ir_pending>=0) && now>=ir_deadline){
        cancel_ir_learning();
        notice="Đã hết thời gian. Chưa lưu thay đổi.";
    }
}
static void ir_too_long(int64_t now){
    expire_ir_learning(now);
    if(ir_learning>=0)notice="Tín hiệu IR quá dài. Bấm nhanh và thử lại.";
}

// Repeated frames (e.g. holding a TV remote) are sent many times. Split the
// burst at long spaces and keep at most two identical frames in a row.
static uint16_t ir_seg_start[IR_MAX_SEGMENTS],ir_seg_len[IR_MAX_SEGMENTS];
static uint8_t ir_seg_keep[IR_MAX_SEGMENTS];
static bool ir_same_segment(const IrFrame *f,int a,int b,int len){
    for(int i=0;i<len;i++){
        int x=(int)f->us[a+i],y=(int)f->us[b+i];
        int diff=x>y?x-y:y-x;
        int tol=100+(x>y?x:y)/8;
        if(diff>tol)return false;
    }
    return true;
}
static void ir_compact(IrFrame *f){
    int count=0,start=0;
    for(int i=1;i<(int)f->n;i+=2){
        if(f->us[i]<IR_SEGMENT_GAP_US)continue;
        int len=i-start;
        if(len<=0)return;
        if(count>=IR_MAX_SEGMENTS)return;
        ir_seg_start[count]=(uint16_t)start;
        ir_seg_len[count]=(uint16_t)len;
        count++;
        start=i+1;
    }
    if(start<(int)f->n){
        if(count>=IR_MAX_SEGMENTS)return;
        ir_seg_start[count]=(uint16_t)start;
        ir_seg_len[count]=(uint16_t)(f->n-start);
        count++;
    }
    if(count<2)return;
    int run=1;
    ir_seg_keep[0]=1;
    for(int s=1;s<count;s++){
        bool same=ir_seg_len[s]==ir_seg_len[s-1] &&
            ir_same_segment(f,ir_seg_start[s],ir_seg_start[s-1],ir_seg_len[s]);
        if(same){
            run++;
            ir_seg_keep[s]=run<=2;
        }else{
            run=1;
            ir_seg_keep[s]=1;
        }
    }
    uint16_t out=0;
    for(int s=0;s<count;s++){
        if(!ir_seg_keep[s])continue;
        if(s>0 && out>0){
            int gap=(int)ir_seg_start[s]-1;
            if(gap>=0 && gap<(int)f->n && (gap&1) && out<IR_MAX_PULSES)
                f->us[out++]=f->us[gap];
        }
        for(int k=0;k<ir_seg_len[s] && out<IR_MAX_PULSES;k++)
            f->us[out++]=f->us[ir_seg_start[s]+k];
    }
    if(out)f->n=out;
}
static void ir_observe_frame(const IrFrame *rx,int64_t now){
    expire_ir_learning(now);
    if(ir_learning<0)return;
    if(!valid_ir_frame(rx)){
        if(rx->n>=2)notice="Tín hiệu IR không hợp lệ, thử lại.";
        return;
    }
    ir_frame.n=rx->n;
    memcpy(ir_frame.us,rx->us,(size_t)rx->n*sizeof(uint32_t));
    ir_compact(&ir_frame);
    if(!valid_ir_frame(&ir_frame)){
        notice="Tín hiệu IR không hợp lệ, thử lại.";
        ir_frame.n=0;
        return;
    }
    ir_pending=ir_learning;
    ir_learning=-1;
    ir_deadline=now+IR_PENDING_US;
    notice="Đã nhận tín hiệu IR. Bấm Lưu nếu đúng lệnh.";
}
