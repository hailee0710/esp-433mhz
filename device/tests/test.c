#include <assert.h>
#include "../main/decode.h"
#include "../main/fan_state.h"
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
    return 0;
}
