#include <assert.h>
#include "../main/decode.h"
#include "../main/fan_state.h"
#include "../main/switch_state.h"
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
    return 0;
}
