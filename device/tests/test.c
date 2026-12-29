#include <assert.h>
#include "../main/decode.h"
#include "../main/rf_state.h"
#include "../main/ir_state.h"
#include "../main/layout.h"
#include "../main/tx_seq.h"
#include "../main/ir_store.h"
#include "../main/backup_format.h"

static Layout m_layout;
static size_t m_layout_len;
static uint8_t m_ir[IR_MAX_PULSES*4];
static size_t m_ir_len;
static char m_ir_key[16];
static int m_read_calls,m_write_calls,m_commit_calls,m_erase_calls;
static int m_fail_read_at=-1,m_fail_write_at=-1,m_fail_commit_at=-1;
static void mock_reset_counters(void){
    m_read_calls=m_write_calls=m_commit_calls=m_erase_calls=0;
    m_fail_read_at=m_fail_write_at=m_fail_commit_at=-1;
}
static int mock_read(const char *key,void *buf,size_t *len){
    m_read_calls++;
    if(m_fail_read_at==m_read_calls)return -1;
    if(!strcmp(key,"layout")){
        if(*len<m_layout_len)return -1;
        memcpy(buf,&m_layout,m_layout_len);
        *len=m_layout_len;
        return 0;
    }
    if(!strcmp(key,m_ir_key)){
        if(*len<m_ir_len)return -1;
        memcpy(buf,m_ir,m_ir_len);
        *len=m_ir_len;
        return 0;
    }
    return -1;
}
static int mock_write(const char *key,const void *buf,size_t len){
    m_write_calls++;
    if(m_fail_write_at==m_write_calls)return -1;
    if(!strcmp(key,"layout")){
        if(len>sizeof m_layout)return -1;
        memcpy(&m_layout,buf,len);
        m_layout_len=len;
        return 0;
    }
    if(!strcmp(key,m_ir_key)){
        if(len>sizeof m_ir)return -1;
        memcpy(m_ir,buf,len);
        m_ir_len=len;
        return 0;
    }
    return -1;
}
static int mock_erase(const char *key){
    m_erase_calls++;
    if(!strcmp(key,m_ir_key))m_ir_len=0;
    return 0;
}
static int mock_commit(void){
    m_commit_calls++;
    return m_fail_commit_at==m_commit_calls?-1:0;
}
static const IrStoreOps mock_ops={mock_read,mock_write,mock_erase,mock_commit};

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
    c=0xFCAE76A6u;
    assert(rf_check(c)==10);
    for(int i=0;i<32;i++){
        int one=(c>>(31-i))&1;
        p[2*i]=one?750:250;p[2*i+1]=one?-250:-750;
    }
    p[64]=300;p[65]=-8000;
    assert(decode(p,66,false).code==c && decode(p,66,false).protocol==RAW32);
    c=rf_next_code(c,1);
    for(int i=0;i<32;i++){
        int one=(c>>(31-i))&1;
        p[2*i]=one?750:250;p[2*i+1]=one?-250:-750;
    }
    p[64]=300;p[65]=-8000;
    assert(decode(p,66,false).code==c && decode(p,66,false).protocol==RAW32);
    uint32_t s3=0xFCAE7CF9u, s6=0xFCAE7C24u;
    assert(!rf_same_key(s3,s6));
    assert(rf_next_code(s3,1)==0xFCAE7C8Eu);
    assert(rf_same_key(s3,rf_next_code(s3,1)));
    assert(rf_next_code(s6,1)==0xFCAE7C35u);
    assert(rf_same_key(s6,rf_next_code(s6,7)));
    uint32_t rc=0x12345819u;
    rc=(rc&~15u)|((8^1^8)&15);
    assert(rf_raw32_replayable(rc));
    assert(!rf_raw32_replayable(0));

    // Học RF RAW32: cần hai khung khớp cách nhau 20..300 ms.
    rf_cancel_learning();
    rf_begin_learning(7,0);
    observe_rf_raw(rc,100);
    assert(rf_pending<0);
    observe_rf_raw(rc,42000);
    assert(rf_pending==7 && rf_pending_kind==BTN_RAW32 && rf_pending_code==rc);
    assert(rf_learning==-1);
    rf_cancel_learning();
    assert(rf_pending<0);
    // Học RF cố định EV1527 / PT2262.
    Decode sw={EV1527,0x123456,24,350};
    rf_begin_learning(9,0);
    observe_rf_fixed(&sw,100);
    assert(rf_pending<0);
    observe_rf_fixed(&sw,42000);
    assert(rf_pending==9 && rf_pending_kind==BTN_EV1527 &&
           rf_pending_code==0x123456 && rf_pending_unit==350);
    rf_cancel_learning();
    Decode pt={PT2262,0x654321,24,350};
    rf_begin_learning(10,0);
    observe_rf_fixed(&pt,100);
    observe_rf_fixed(&pt,42000);
    assert(rf_pending==10 && rf_pending_kind==BTN_PT2262 && rf_pending_code==0x654321);
    rf_cancel_learning();
    Decode badproto={RC_SWITCH,1,24,350},badbits={EV1527,1,16,350};
    assert(!rf_fixed_replayable(&badproto) && !rf_fixed_replayable(&badbits));
    rf_begin_learning(5,100);
    rf_expire_learning(16000000);
    assert(rf_learning==-1 && rf_pending==-1);

    // Học IR.
    assert(valid_layout(&layout));
    IrFrame ir,ir_bad,rep;
    make_ir_frame(&ir);
    assert(valid_ir_frame(&ir));
    begin_ir_learning(3,1000);
    assert(ir_learning==3 && ir_pending<0);
    ir_observe_frame(&ir,2000);
    assert(ir_pending==3 && ir_learning==-1 && ir_frame.n==ir.n);
    for(int i=0;i<ir.n;i++)assert(ir_frame.us[i]==ir.us[i]);
    IrFrame other=ir;other.us[0]=8000;
    ir_observe_frame(&other,4000);
    assert(ir_pending==3 && ir_frame.us[0]==9000);
    expire_ir_learning(3000+IR_PENDING_US);
    assert(ir_pending<0 && ir_frame.n==0);
    ir_observe_frame(&ir,100);
    assert(ir_pending<0 && ir_frame.n==0);
    begin_ir_learning(6,0);
    ir_bad=ir;ir_bad.us[2]=50;
    ir_observe_frame(&ir_bad,100);
    assert(ir_learning==6 && ir_pending<0 && ir_frame.n==0);
    ir_bad=ir;ir_bad.n=IR_MIN_PULSES-1;
    ir_observe_frame(&ir_bad,100);
    assert(ir_learning==6 && ir_pending<0);
    ir_too_long(200);
    assert(ir_learning==6);
    cancel_ir_learning();
    begin_ir_learning(6,0);expire_ir_learning(IR_LEARN_US);
    assert(ir_learning<0);

    // Khung IR lặp lại: giữ tối đa hai đoạn giống nhau.
    int n=0;uint16_t a[3]={600,400,600},b[3]={900,350,560};
    for(int i=0;i<3;i++)rep.us[n++]=a[i];
    for(int r=0;r<4;r++){
        rep.us[n++]=30000;
        for(int i=0;i<3;i++)rep.us[n++]=b[i];
    }
    rep.n=(uint16_t)n;
    begin_ir_learning(7,0);
    ir_observe_frame(&rep,1000);
    assert(ir_pending==7);
    assert(ir_frame.n==11);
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

    // Layout mới: thiết bị RF/IR, nút tự do, hold_ms.
    Layout l={.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1,.ir_gen=1};
    assert(valid_layout(&l));
    l.devices[0].id=layout_alloc_id(&l,true);
    l.devices[0].type=DEV_RF;
    strcpy(l.devices[0].name,"Đèn khách");
    assert(valid_layout(&l));
    l.devices[1].id=layout_alloc_id(&l,true);
    l.devices[1].type=DEV_IR;
    strcpy(l.devices[1].name,"Điều hòa");
    assert(valid_layout(&l));
    l.devices[2].id=l.devices[1].id;
    l.devices[2].type=DEV_RF;
    strcpy(l.devices[2].name,"Trùng ID");
    assert(!valid_layout(&l));
    l.devices[2].id=layout_alloc_id(&l,true);
    l.devices[2].type=2;
    strcpy(l.devices[2].name,"Sai loại");
    assert(!valid_layout(&l));
    l.devices[2].type=DEV_RF;
    strcpy(l.devices[2].name,"bad\"name");
    assert(!valid_layout(&l));
    strcpy(l.devices[2].name,"Ổ cắm");
    assert(valid_layout(&l));
    l.devices[2].id=0;l.devices[2].name[0]=0;

    l.buttons[0].id=layout_alloc_id(&l,false);
    l.buttons[0].dev=0;l.buttons[0].kind=BTN_EMPTY;
    l.buttons[0].hold_ms=0;
    strcpy(l.buttons[0].name,"Tắt");
    assert(valid_layout(&l));
    l.buttons[0].hold_ms=BUTTON_HOLD_MAX_MS+1;
    assert(!valid_layout(&l));
    l.buttons[0].hold_ms=3000;
    l.buttons[0].kind=BTN_RAW32;l.buttons[0].code=rc;
    assert(valid_layout(&l));
    assert(layout_find_button(&l,l.buttons[0].id)==0);
    l.buttons[1].id=layout_alloc_id(&l,false);
    l.buttons[1].dev=0;l.buttons[1].kind=BTN_EV1527;
    l.buttons[1].code=0x123456;l.buttons[1].unit=350;
    l.buttons[1].hold_ms=0;
    strcpy(l.buttons[1].name,"Sáng");
    assert(valid_layout(&l));
    l.buttons[1].unit=100;
    assert(!valid_layout(&l));
    l.buttons[1].unit=350;
    l.buttons[2].id=layout_alloc_id(&l,false);
    l.buttons[2].dev=1;l.buttons[2].kind=BTN_IR;
    l.buttons[2].code=0;l.buttons[2].unit=ir.n;
    l.buttons[2].hold_ms=5000;
    strcpy(l.buttons[2].name,"Mát");
    assert(valid_layout(&l));
    l.buttons[2].unit=2;
    assert(!valid_layout(&l));
    l.buttons[2].unit=ir.n;
    l.buttons[3].id=layout_alloc_id(&l,false);
    l.buttons[3].dev=1;l.buttons[3].kind=BTN_PT2262;
    l.buttons[3].code=0x654321;l.buttons[3].unit=350;
    strcpy(l.buttons[3].name,"Nóng");
    assert(valid_layout(&l));
    l.buttons[4].id=l.buttons[0].id;
    l.buttons[4].dev=0;l.buttons[4].kind=BTN_EMPTY;
    strcpy(l.buttons[4].name,"Trùng nút");
    assert(!valid_layout(&l));
    l.buttons[4].id=layout_alloc_id(&l,false);
    l.buttons[4].dev=0;l.buttons[4].kind=BTN_EMPTY;l.buttons[4].code=1;
    strcpy(l.buttons[4].name,"Rỗng sai");
    assert(!valid_layout(&l));
    l.buttons[4].id=0;l.buttons[4].code=0;l.buttons[4].name[0]=0;

    l.devices[0].id=0;
    l.buttons[0].id=0;
    l.buttons[1].id=0;
    layout_compact(&l);
    assert(valid_layout(&l));
    assert(l.devices[0].id==2 && l.devices[1].id==0 && l.devices[2].id==0);
    assert(l.buttons[0].dev==0 && l.buttons[1].dev==0);
    assert(layout_find_device(&l,l.devices[0].id)==0);
    assert(layout_find_button(&l,l.buttons[0].id)==0);
    // Tên tối đa 32 byte UTF-8.
    char longest[LAYOUT_NAME_LEN];memset(longest,'a',LAYOUT_NAME_LEN-1);longest[LAYOUT_NAME_LEN-1]=0;
    strcpy(l.devices[0].name,longest);
    assert(valid_layout(&l));
    char toolong[LAYOUT_NAME_LEN+1];memset(toolong,'a',LAYOUT_NAME_LEN);toolong[LAYOUT_NAME_LEN]=0;
    assert(!valid_layout_name(toolong));
    assert(!valid_layout_name(""));
    assert(!valid_layout_name("a\\b"));
    char nonul[LAYOUT_NAME_LEN];memset(nonul,'a',sizeof nonul);
    assert(!valid_layout_name(nonul));
    memset(l.devices[0].name,'a',LAYOUT_NAME_LEN);
    assert(!valid_layout(&l));

    // tx_seq theo button id: xóa/compact không làm lẫn counter sang nút khác,
    // học lại reset counter.
    TxSeq seq;
    tx_seq_clear(&seq);
    Layout tl={.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1,.ir_gen=1};
    tl.devices[0].id=1;tl.devices[0].type=DEV_RF;
    strcpy(tl.devices[0].name,"Quạt");
    tl.buttons[0].id=10;tl.buttons[0].dev=0;tl.buttons[0].kind=BTN_RAW32;
    tl.buttons[0].code=rc;strcpy(tl.buttons[0].name,"Nút A");
    tl.buttons[1].id=11;tl.buttons[1].dev=0;tl.buttons[1].kind=BTN_RAW32;
    tl.buttons[1].code=rc;strcpy(tl.buttons[1].name,"Nút B");
    assert(valid_layout(&tl));
    tx_seq_inc(&seq,&tl,10);
    tx_seq_inc(&seq,&tl,10);
    assert(*tx_seq_ref(&seq,&tl,10)==2);
    assert(*tx_seq_ref(&seq,&tl,11)==0);
    tl.buttons[0].id=0;
    layout_compact(&tl);
    assert(layout_find_button(&tl,11)==0);
    assert(*tx_seq_ref(&seq,&tl,11)==0);
    tx_seq_inc(&seq,&tl,11);
    tx_seq_inc(&seq,&tl,11);
    assert(*tx_seq_ref(&seq,&tl,11)==2);
    tx_seq_reset(&seq,11);
    assert(*tx_seq_ref(&seq,&tl,11)==0);
    tx_seq_clear(&seq);
    assert(*tx_seq_ref(&seq,&tl,11)==0);

    // Giới hạn backup/restore đồng bộ cho trường hợp biên 64 frame × 1024 xung.
    size_t worst=sizeof(BackupHeader)+sizeof(Layout);
    for(int i=0;i<MAX_BUTTONS;i++)
        worst+=sizeof(BackupFrame)+(size_t)IR_MAX_PULSES*sizeof(uint32_t);
    assert(worst<=BACKUP_MAX_SIZE);
    assert(worst==(size_t)BACKUP_MAX_SIZE);

    // Lưu IR nguyên tử: lỗi ở từng bước ghi/commit phải rollback layout + frame cũ.
    Layout cur={.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1,.ir_gen=1};
    cur.devices[0].id=1;cur.devices[0].type=DEV_IR;
    strcpy(cur.devices[0].name,"Điều hòa");
    cur.buttons[0].id=5;cur.buttons[0].dev=0;cur.buttons[0].kind=BTN_EMPTY;
    cur.buttons[0].hold_ms=3000;strcpy(cur.buttons[0].name,"Mát");
    assert(valid_layout(&cur));
    ir_store_key(m_ir_key,sizeof m_ir_key,cur.ir_gen,cur.buttons[0].id);
    mock_reset_counters();
    m_layout=cur;m_layout_len=sizeof cur;m_ir_len=0;
    Layout out;
    make_ir_frame(&ir);
    assert(ir_store_save(&mock_ops,&cur,0,&ir,&out));
    assert(out.buttons[0].kind==BTN_IR && out.buttons[0].unit==ir.n);
    assert(m_ir_len==(size_t)ir.n*sizeof(uint32_t));
    assert(memcmp(m_ir,ir.us,m_ir_len)==0);
    Layout old_state=out;
    Layout saved_layout=m_layout;
    size_t saved_layout_len=m_layout_len;
    uint8_t saved_ir[IR_MAX_PULSES*4];
    memcpy(saved_ir,m_ir,m_ir_len);
    size_t saved_ir_len=m_ir_len;
    IrFrame ir2=ir;
    ir2.us[0]=8000;
    for(int mode=0;mode<4;mode++){
        m_layout=saved_layout;m_layout_len=saved_layout_len;
        memcpy(m_ir,saved_ir,saved_ir_len);m_ir_len=saved_ir_len;
        mock_reset_counters();
        if(mode==0)m_fail_read_at=1;
        else if(mode==1)m_fail_write_at=1;
        else if(mode==2)m_fail_write_at=2;
        else m_fail_commit_at=1;
        Layout out2=old_state;
        assert(!ir_store_save(&mock_ops,&old_state,0,&ir2,&out2));
        assert(m_layout_len==saved_layout_len &&
               memcmp(&m_layout,&saved_layout,saved_layout_len)==0);
        assert(m_ir_len==saved_ir_len &&
               memcmp(m_ir,saved_ir,saved_ir_len)==0);
        assert(out2.buttons[0].kind==old_state.buttons[0].kind &&
               out2.buttons[0].unit==old_state.buttons[0].unit);
    }
    // Fault-injection bước kích hoạt layout restore (write layout / commit lỗi).
    Layout old_l=old_state;
    Layout new_l=old_state;
    new_l.ir_gen=ir_store_next_gen(old_l.ir_gen);
    ir_store_key(m_ir_key,sizeof m_ir_key,new_l.ir_gen,new_l.buttons[0].id);
    m_layout=old_l;m_layout_len=sizeof old_l;m_ir_len=sizeof(uint32_t);
    for(int mode=0;mode<2;mode++){
        m_layout=old_l;m_layout_len=sizeof old_l;m_ir_len=sizeof(uint32_t);
        mock_reset_counters();
        if(mode==0)m_fail_write_at=1;
        else m_fail_commit_at=1;
        assert(!ir_store_activate(&mock_ops,&old_l,&new_l));
        assert(m_layout_len==sizeof old_l && memcmp(&m_layout,&old_l,sizeof old_l)==0);
        assert(m_ir_len==0);
    }
    ir_store_key(m_ir_key,sizeof m_ir_key,old_l.ir_gen,old_l.buttons[0].id);
    m_layout=old_l;m_layout_len=sizeof old_l;m_ir_len=sizeof(uint32_t);
    mock_reset_counters();
    assert(ir_store_activate(&mock_ops,&old_l,&new_l));
    assert(m_layout_len==sizeof new_l && memcmp(&m_layout,&new_l,sizeof new_l)==0);
    assert(m_ir_len==0);
    return 0;
}
