#include <assert.h>
#include "../main/decode.h"
#include "../main/fan_state.h"
#include "../main/switch_state.h"
#include "../main/ir_state.h"
static void make_ir_frame(IrFrame *f){
    int n=0;
    f->us[n++]=9000;f->us[n++]=4500;
    for(int i=0;i<16;i++){
        f->us[n++]=560;
        f->us[n++]=(i&1)?1690:560;
    }
    f->us[n++]=560;
    f->n=(uint16_t)n;
}
int main(void){
    uint32_t c=0x12345819u;
    c=(c&~15u)|((8^1^8)&15);
    int p[66]={0};
    for(int i=0;i<32;i++){
        int one=(c>>(31-i))&1;
        p[2*i]=one?750:250;p[2*i+1]=one?-250:-750;
    }
    p[64]=250;p[65]=-8500;
    assert(decode(p,66,false).code==c && decode(p,66,false).protocol==RAW32);
    assert(!decode(p,66,true).protocol);
    assert(valid_profiles(&profiles));
    begin_learning(1,0);observe_fan_code(c,true,100);
    assert(pending_slot<0);
    observe_fan_code(c,true,42000);assert(pending_slot==1&&!profiles.codes[1]);
    profiles.codes[1]=pending_code;cancel_learning();
    for(unsigned i=0;i<40;i++)assert(same_key(c,next_code(c,i)));
    observe_fan_code(c,false,50000);assert(fan_states[0].requested==1&&fan_states[0].speed==-1);
    observe_fan_code(next_code(c,1),true,600000);assert(fan_states[0].speed==1&&fan_states[1].speed==-1);
    profiles.codes[2]=c;assert(!valid_profiles(&profiles));profiles.codes[2]=0;
    profiles.codes[9]=c;assert(!valid_profiles(&profiles));profiles.codes[9]=0;
    begin_learning(5,100);expire_learning(16000000);assert(learning==-1);
    Decode sw={EV1527,0x123456,24,350};
    begin_switch_learning(0,0);observe_switch_code(&sw,100);assert(sw_pending<0);
    observe_switch_code(&sw,42000);assert(sw_pending==0&&sw_learning==-1);
    switches.slots[0]=(SwitchCode){.code=0x123456,.unit=350,.protocol=EV1527,.bits=24,.used=1};
    cancel_switch_learning();assert(valid_switches(&switches)&&switch_mask()==1);
    begin_switch_learning(1,100000);observe_switch_code(&sw,100100);observe_switch_code(&sw,142100);
    assert(sw_pending<0);
    begin_switch_learning(2,200000);expire_switch_learning(16200000);assert(sw_learning<0);
    Decode okf={PT2262,1,24,350},badproto={RC_SWITCH,1,24,350},badbits={EV1527,1,16,350};
    assert(switch_replayable(&okf)&&!switch_replayable(&badproto)&&!switch_replayable(&badbits));
    Decode sw2={EV1527,0x654321,24,350};
    begin_switch_learning(3,300000);
    observe_switch_code(&sw2,300100);observe_switch_code(&sw2,700100);assert(sw_pending<0);
    observe_switch_code(&sw2,742100);assert(sw_pending==3);cancel_switch_learning();

    IrFrame ir,ir_bad,rep,distinct;
    make_ir_frame(&ir);
    assert(valid_ir_frame(&ir));
    begin_ir_learning(3,1000);
    assert(ir_learning==3&&ir_pending<0);
    ir_observe_frame(&ir,2000);
    assert(ir_pending==3&&ir_learning==-1&&ir_frame.n==ir.n);
    for(int i=0;i<ir.n;i++)assert(ir_frame.us[i]==ir.us[i]);
    IrFrame other=ir;other.us[0]=8000;
    ir_observe_frame(&other,4000);
    assert(ir_pending==3&&ir_frame.us[0]==9000);
    expire_ir_learning(3000+IR_PENDING_US);
    assert(ir_pending<0&&ir_frame.n==0);
    ir_observe_frame(&ir,100);
    assert(ir_pending<0&&ir_frame.n==0);
    begin_ir_learning(6,0);
    ir_bad=ir;ir_bad.us[2]=50;
    ir_observe_frame(&ir_bad,100);
    assert(ir_learning==6&&ir_pending<0&&ir_frame.n==0);
    ir_bad=ir;ir_bad.n=IR_MIN_PULSES-1;
    ir_observe_frame(&ir_bad,100);
    assert(ir_learning==6&&ir_pending<0);
    ir_too_long(200);
    assert(ir_learning==6);
    cancel_ir_learning();
    begin_ir_learning(6,0);expire_ir_learning(IR_LEARN_US);
    assert(ir_learning<0);

    // Repeated valid segments: keep the first frame and one repeat only.
    int n=0;uint16_t a[3]={600,400,600},b[3]={900,350,560};
    for(int i=0;i<3;i++)rep.us[n++]=a[i];
    for(int r=0;r<4;r++){
        rep.us[n++]=30000;
        for(int i=0;i<3;i++)rep.us[n++]=b[i];
    }
    rep.n=(uint16_t)n;
    assert(rep.n==19);
    begin_ir_learning(7,0);
    ir_observe_frame(&rep,1000);
    assert(ir_pending==7&&ir_frame.n==11);
    for(int i=0;i<3;i++)assert(ir_frame.us[i]==a[i]);
    assert(ir_frame.us[3]==30000);
    for(int i=0;i<3;i++)assert(ir_frame.us[4+i]==b[i]);
    assert(ir_frame.us[7]==30000);
    for(int i=0;i<3;i++)assert(ir_frame.us[8+i]==b[i]);
    cancel_ir_learning();
    // Distinct segments are all preserved.
    n=0;
    for(int i=0;i<3;i++)distinct.us[n++]=a[i];
    distinct.us[n++]=20000;
    for(int i=0;i<3;i++)distinct.us[n++]=b[i];
    distinct.us[n++]=25000;
    uint16_t seg_c[3]={700,450,700};
    for(int i=0;i<3;i++)distinct.us[n++]=seg_c[i];
    distinct.n=(uint16_t)n;
    begin_ir_learning(8,0);
    ir_observe_frame(&distinct,1000);
    assert(ir_pending==8&&ir_frame.n==distinct.n);
    cancel_ir_learning();
    // Gaps longer than 65 ms stay inside one command (long multi-part AC frames).
    IrFrame longgap={0};
    n=0;
    for(int i=0;i<3;i++)longgap.us[n++]=a[i];
    longgap.us[n++]=120000;
    for(int i=0;i<3;i++)longgap.us[n++]=b[i];
    longgap.n=(uint16_t)n;
    assert(longgap.n==7&&valid_ir_frame(&longgap));
    begin_ir_learning(9,0);
    ir_observe_frame(&longgap,1000);
    assert(ir_pending==9&&ir_frame.n==7&&ir_frame.us[3]==120000);
    cancel_ir_learning();
    IrFrame huge={0};
    huge.n=IR_MAX_PULSES;
    for(int i=0;i<huge.n;i++)huge.us[i]=2000;
    assert(!valid_ir_frame(&huge));
    for(int i=0;i<huge.n;i++)huge.us[i]=1900;
    assert(valid_ir_frame(&huge));
    make_ir_frame(&ir_bad);ir_bad.us[0]=IR_MAX_PULSE_US+1;
    assert(!valid_ir_frame(&ir_bad));
    ir_bad.us[0]=IR_MAX_PULSE_US;
    assert(valid_ir_frame(&ir_bad));

    IrSlots slots={.magic=IR_MAGIC};
    assert(valid_ir_slots(&slots));
    slots.slots[0].used=1;slots.slots[0].n=10;
    strcpy(slots.slots[0].name,"Đèn khách");
    assert(valid_ir_slots(&slots));
    memset(slots.slots[0].name,0,sizeof slots.slots[0].name);
    assert(valid_ir_slots(&slots));
    strcpy(slots.slots[0].name,"a\"b");
    assert(!valid_ir_slots(&slots));
    strcpy(slots.slots[0].name,"ok");
    slots.slots[0].n=IR_MIN_PULSES-1;
    assert(!valid_ir_slots(&slots));
    slots.slots[0].n=IR_MAX_PULSES+1;
    assert(!valid_ir_slots(&slots));
    slots.slots[0].n=10;slots.magic=0;
    assert(!valid_ir_slots(&slots));
    IrSlots names={.magic=IR_MAGIC};
    assert(!set_ir_name(&names,5,"Đèn khách"));
    names.slots[5].used=1;names.slots[5].n=10;
    assert(set_ir_name(&names,5,"Đèn khách"));
    assert(strcmp(names.slots[5].name,"Đèn khách")==0);
    assert(set_ir_name(&names,5,"Điều hòa phòng ngủ"));
    assert(strcmp(names.slots[5].name,"Điều hòa phòng ngủ")==0);
    assert(!set_ir_name(&names,5,""));
    char maxname[IR_NAME_LEN];memset(maxname,'a',IR_NAME_LEN-1);maxname[IR_NAME_LEN-1]=0;
    assert(set_ir_name(&names,5,maxname));
    char longname[IR_NAME_LEN+1];memset(longname,'a',IR_NAME_LEN);longname[IR_NAME_LEN]=0;
    assert(!set_ir_name(&names,5,longname));
    assert(!set_ir_name(&names,32,"x"));
    assert(!set_ir_name(&names,-1,"x"));
    assert(!set_ir_name(&names,5,"a\"b"));
    assert(!set_ir_name(&names,5,"a\\b"));
    assert(!set_ir_name(&names,5,"a\nb"));
    IrSlots saved_ir=ir_slots;
    ir_slots=(IrSlots){.magic=IR_MAGIC};
    ir_slots.slots[0].used=1;
    ir_slots.slots[31].used=1;
    assert(ir_mask()==0x80000001u);
    ir_slots=saved_ir;
    return 0;
}
