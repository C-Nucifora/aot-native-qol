#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "runtime.h"
/* runtime/runtime.c, the frozen session runtime, unchanged. The backend is a
 * fake checkpoint over SYNTHETIC code and clock-guard bytes and a timer word. */
static const uint8_t stock[8]={0x0f,0x28,0xc1,0xf3,0x0f,0x11,0x43,0x14};
static const uint8_t clock_bytes[5]={0xf3,0x0f,0x5d,0xc8,0x90};
static const uint8_t experiment[8]={0xe9,0x10,0x20,0x30,0x40,0x90,0x90,0x90};
static uint8_t code[8],guard[5];
static volatile uint32_t timer,moved;
static volatile uint32_t *timer_at;
static unsigned mode,enters,leaves,patches,entered,missing;
static int enter_ok,patch_result,patch_writes;
static int enter(void *context,FpsCheckpoint *c){
    assert(context==(void *)5 && !entered);enters++;
    if(!enter_ok)return 0;
    entered=1;*c=(FpsCheckpoint){code,guard,timer_at,mode,7};
    if(missing==1)c->lease=0;
    if(missing==2)c->code=0;
    if(missing==3)c->clock_guard=0;
    if(missing==4)c->timer=0;
    return 1;
}
static void leave(void *context,FpsCheckpoint *c){
    assert(context==(void *)5 && entered && c->lease==7);entered=0;leaves++;
}
static int patch(void *context,FpsCheckpoint *c,const uint8_t *before,const uint8_t *after){
    assert(context==(void *)5 && entered && c->code==code && !memcmp(code,before,8) && memcmp(before,after,8));
    patches++;if(patch_result>0 && patch_writes)memcpy(code,after,8);
    return patch_result;
}
static const FpsBackend backend={(void *)5,enter,leave,patch};
static FpsRuntime r;
static void start(void){
    memcpy(code,stock,8);memcpy(guard,clock_bytes,5);timer=16666;moved=0;timer_at=&timer;mode=1;
    enters=leaves=patches=entered=missing=0;enter_ok=patch_result=patch_writes=1;
    fps_runtime_init(&r,stock,clock_bytes,experiment);
}
static FpsResult at(uint64_t now){return fps_runtime_checkpoint(&r,&backend,now);}
int main(void){
    /* Exactly the seven production targets. */
    for(unsigned t=0;t<=1000;t++)
        assert(fps_runtime_supports_target(t)==(t==0||t==60||t==90||t==120||t==144||t==165||t==240));
    assert(!fps_runtime_supports_target(UINT32_MAX));
    /* A fresh runtime is stock and needs no checkpoint at all. */
    start();assert(at(1)==FPS_DISABLED && !enters);
    /* Each high target patches once and writes floor(10^6/target) microseconds;
     * a session never expires; 60 restores stock bytes and the native interval. */
    const unsigned targets[6]={90,120,144,165,240,0};
    const uint32_t intervals[6]={11111,8333,6944,6060,4166,0};
    for(unsigned i=0;i<6;i++){
        start();assert(fps_runtime_select(&r,targets[i],100)==FPS_OK);
        assert(at(101)==FPS_OK && patches==1 && !memcmp(code,experiment,8) && timer==intervals[i]);
        assert(r.owned && r.owned_timer==&timer && r.owned_interval==intervals[i] && enters==1 && leaves==1);
        assert(at(101+86400000u)==FPS_OK && patches==1 && timer==intervals[i] && leaves==2);
        assert(fps_runtime_select(&r,60,86400200u)==FPS_OK);
        assert(at(86400201u)==FPS_DISABLED && patches==2 && !memcmp(code,stock,8) && timer==16666 && !r.owned && leaves==3);
        assert(at(86400202u)==FPS_DISABLED && enters==3);
    }
    /* Native 30 Hz scene: stock bytes and 33332 us even while a high target is
     * selected; after the native setter restores 16666 the target resumes. */
    start();assert(fps_runtime_select(&r,144,10)==FPS_OK && at(11)==FPS_OK);
    mode=2;assert(at(12)==FPS_DISABLED && !memcmp(code,stock,8) && timer==33332 && !r.owned && r.enabled);
    mode=1;timer=16666;assert(at(13)==FPS_OK && !memcmp(code,experiment,8) && timer==6944 && patches==3);
    /* Changing between high targets rewrites only the interval. */
    assert(fps_runtime_select(&r,240,14)==FPS_OK && at(15)==FPS_OK && patches==3 && timer==4166);
    start();mode=2;timer=33332;assert(fps_runtime_select(&r,144,1)==FPS_OK && at(2)==FPS_DISABLED && !patches && timer==33332);
    /* Not owned: a foreign change is a conflict. Nothing is written, the
     * checkpoint is released, and the runtime stays usable. */
    for(unsigned c=0;c<5;c++){
        start();assert(fps_runtime_select(&r,144,1)==FPS_OK);
        if(c==0)code[3]^=1;
        if(c==1)guard[4]^=1;
        if(c==2)mode=0;
        if(c==3)mode=3;
        if(c==4)timer=12345;
        uint8_t before[8];memcpy(before,code,8);uint32_t interval=timer;
        assert(at(2)==FPS_CONFLICT && !patches && !memcmp(code,before,8) && timer==interval && leaves==1 && !r.fatal && !r.owned);
        memcpy(code,stock,8);memcpy(guard,clock_bytes,5);mode=1;timer=16666;
        assert(at(3)==FPS_OK && timer==6944);
    }
    /* Owned: the same changes, a moved timer, or a missing checkpoint field
     * are fatal. The checkpoint stays held and everything later is refused. */
    for(unsigned c=0;c<9;c++){
        start();assert(fps_runtime_select(&r,144,1)==FPS_OK);
        if(c<5)assert(at(2)==FPS_OK);
        if(c==0)code[0]^=1;
        if(c==1)guard[0]^=1;
        if(c==2)mode=3;
        if(c==3)timer=12345;
        if(c==4){moved=6944;timer_at=&moved;}
        if(c>=5)missing=c-4;
        unsigned released=leaves;
        assert(at(3)==FPS_FATAL_HELD && r.fatal && entered && leaves==released);
        assert(at(4)==FPS_FATAL_HELD && enters==(c<5?2u:1u));
        assert(fps_runtime_select(&r,60,5)==FPS_BAD_ARGUMENT && fps_runtime_request(&r,60,5,0)==FPS_BAD_ARGUMENT);
    }
    /* No checkpoint available: nothing changes, a later checkpoint proceeds. */
    start();assert(fps_runtime_select(&r,144,1)==FPS_OK);enter_ok=0;
    assert(at(2)==FPS_NO_CHECKPOINT && !leaves && !patches && timer==16666 && r.enabled && !r.owned);
    enter_ok=1;assert(at(3)==FPS_OK && timer==6944);
    /* A fully restored write failure keeps the previous policy and can be retried. */
    start();assert(fps_runtime_select(&r,144,1)==FPS_OK);patch_result=0;
    assert(at(2)==FPS_WRITE_FAILED && leaves==1 && !memcmp(code,stock,8) && timer==16666 && !r.owned && !r.fatal);
    patch_result=1;assert(at(3)==FPS_OK && timer==6944);
    assert(fps_runtime_select(&r,60,4)==FPS_OK);patch_result=0;
    assert(at(5)==FPS_WRITE_FAILED && r.owned && !memcmp(code,experiment,8) && timer==6944);
    patch_result=1;assert(at(6)==FPS_DISABLED && !r.owned && !memcmp(code,stock,8) && timer==16666);
    /* An uncertain write, or a reported success that wrote nothing, holds. */
    start();assert(fps_runtime_select(&r,144,1)==FPS_OK);patch_result=-1;
    assert(at(2)==FPS_FATAL_HELD && r.fatal && !leaves && timer==16666);
    start();assert(fps_runtime_select(&r,144,1)==FPS_OK);patch_writes=0;
    assert(at(2)==FPS_FATAL_HELD && r.fatal && !leaves && timer==16666);
    /* Bounded experiment: 1..60000 ms, a monotonic clock, expiry rolls back. */
    start();
    assert(fps_runtime_request(&r,144,1000,0)==FPS_BAD_ARGUMENT && fps_runtime_request(&r,144,1000,60001)==FPS_BAD_ARGUMENT);
    assert(fps_runtime_request(&r,61,1000,100)==FPS_BAD_ARGUMENT && fps_runtime_request(&r,144,UINT64_MAX-99u,100)==FPS_BAD_ARGUMENT);
    assert(fps_runtime_request(&r,144,1000,60000)==FPS_OK && fps_runtime_request(&r,144,999,100)==FPS_BAD_ARGUMENT);
    assert(fps_runtime_request(&r,144,1000,1000)==FPS_OK && at(1999)==FPS_OK && timer==6944);
    assert(at(2000)==FPS_DISABLED && !memcmp(code,stock,8) && timer==16666 && !r.enabled);
    assert(fps_runtime_request(&r,240,3000,100)==FPS_OK && at(3001)==FPS_OK && timer==4166);
    assert(fps_runtime_request(&r,60,3002,0)==FPS_OK && at(3003)==FPS_DISABLED && timer==16666);
    start();assert(fps_runtime_request(&r,144,UINT64_MAX-100u,100)==FPS_OK && r.deadline_ms==UINT64_MAX);
    /* A clock that runs backwards disables the target instead of extending it. */
    start();assert(fps_runtime_select(&r,144,100)==FPS_OK && at(101)==FPS_OK);
    assert(at(50)==FPS_DISABLED && !memcmp(code,stock,8) && timer==16666 && !r.enabled);
    assert(fps_runtime_select(&r,144,49)==FPS_BAD_ARGUMENT && fps_runtime_select(&r,144,50)==FPS_OK);
    /* Argument refusals. */
    FpsBackend partial=backend;partial.patch=0;
    assert(fps_runtime_checkpoint(0,&backend,1)==FPS_BAD_ARGUMENT && fps_runtime_checkpoint(&r,0,1)==FPS_BAD_ARGUMENT);
    assert(fps_runtime_checkpoint(&r,&partial,1)==FPS_BAD_ARGUMENT);
    partial=backend;partial.enter=0;assert(fps_runtime_checkpoint(&r,&partial,1)==FPS_BAD_ARGUMENT);
    partial=backend;partial.leave=0;assert(fps_runtime_checkpoint(&r,&partial,1)==FPS_BAD_ARGUMENT);
    assert(fps_runtime_select(0,144,1)==FPS_BAD_ARGUMENT && fps_runtime_request(0,144,1,1)==FPS_BAD_ARGUMENT);
    assert(fps_runtime_select(&r,61,100)==FPS_BAD_ARGUMENT && fps_runtime_select(&r,300,100)==FPS_BAD_ARGUMENT);
    puts("runtime checks passed: targets and intervals, session without expiry, native30 hold and resume, conflict versus held fatal, write failures, bounded expiry, clock rollback");
    return 0;
}
