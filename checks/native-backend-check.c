#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_backend.h"
/* runtime/native_backend.c, the frozen session backend, unchanged, in a fake
 * image whose guard bytes are SYNTHETIC: they are taken from the image itself.
 * The original mode setters are native code and cannot run here, so native
 * mode changes are not covered; everything reached through the hooked Wait
 * and the public calls is. */
typedef struct {void *base,*allocation;uint32_t allocation_protect,pad;size_t size;uint32_t state,protect,type,pad2;} FpsMemoryInfo;
#define SIZE 0xd00000u
#define TIMER 0xc90000u
#define DATA 0xc90100u
#define EVENT 0xc90200u
#define POOL 0xca0000u
#define HANDLE ((void *)(uintptr_t)0x5151)
#define INTERVAL (*(volatile uint32_t *)(image+DATA+16))
static const uint32_t flow_rva[6]={0xddf24,0x439c40,0x439de0,0x442600,0xde6a0,0xde760};
static const uint32_t flow_length[6]={47,148,150,128,72,68};
static const uint32_t mode_rva[12]={0xdcd3a,0xdcd48,0xdd0e8,0xdd472,0xde837,0xde843,0xde859,0xde899,0x2db0d2,0x2db3fa,0x2de5e1,0x2de679};
static const unsigned to30[12]={1,0,0,0,1,0,0,1,0,0,0,0};
static uint8_t *image,*pristine,flows[6][150];
static FpsPrivateGuards g;
static FpsSessionStatus st;
static unsigned long thread=77,terminated;
static unsigned long long now=1000000;
static unsigned pool,other_base;
static jmp_buf stop;
static unsigned long (*owner_wait)(void *,unsigned long);
void *GetModuleHandleW(const uint16_t *name){assert(!name);return other_base?image+0x10000:image;}
unsigned long GetCurrentThreadId(void){return thread;}
unsigned long long GetTickCount64(void){return now;}
unsigned long WaitForSingleObject(void *h,unsigned long t){(void)h;(void)t;return 0;}
void *GetCurrentProcess(void){return (void *)(intptr_t)-1;}
int TerminateProcess(void *p,unsigned int code){assert(p==(void *)(intptr_t)-1);terminated=code;longjmp(stop,1);}
size_t VirtualQuery(const void *p,FpsMemoryInfo *m,size_t n){
    assert(n==sizeof(*m));
    if((const uint8_t *)p<image || (const uint8_t *)p>=image+SIZE)return 0;
    *m=(FpsMemoryInfo){image,image,0x40,0,SIZE,0x1000,0x40,0x1000000,0};return sizeof(*m);
}
static unsigned fail_timing_write;
int VirtualProtect(void *p,size_t n,unsigned long f,unsigned long *old){
    (void)n;(void)f;if(fail_timing_write && (uint8_t *)p==image+0xde081)return 0;
    *old=0x20;return 1;
}
int FlushInstructionCache(void *h,const void *p,size_t n){(void)h;(void)p;(void)n;return 1;}
/* Near allocations come from a pool inside the image; nothing is ever freed. */
void *VirtualAlloc(void *p,size_t n,unsigned long t,unsigned long f){(void)p;(void)t;(void)f;assert(n<=0x100 && pool<0x100);return image+POOL+0x100*pool++;}
int VirtualFree(void *p,size_t n,unsigned long t){(void)p;(void)n;(void)t;assert(!"retained allocations are never freed");return 0;}
static void build(void){
    image=aligned_alloc(4096,SIZE);pristine=malloc(SIZE);assert(image && pristine);
    for(size_t i=0;i<SIZE;i++)image[i]=(uint8_t)(i*29u+3u);
    for(unsigned i=0;i<12;i++){
        uint8_t *p=image+mode_rva[i];int32_t d=(int32_t)((to30[i]?0xde760u:0xde6a0u)-(mode_rva[i]+5u));
        p[0]=(i==4 || i==5)?0xe9:0xe8;memcpy(p+1,&d,4);
        g.mode_calls[i].rva=mode_rva[i];memcpy(g.mode_calls[i].expected,p,5);
    }
    float cap=0.05f;memcpy(image+0xa8914c,&cap,4);memcpy(g.simulation_cap,&cap,4);
    memcpy(g.timing,image+0xde081,8);memcpy(g.clock,image+0xde04d,5);
    memcpy(g.timestamp,image+0xde06b,4);memcpy(g.wait_call,image+0xddf40,6);
    for(unsigned i=0;i<6;i++){memcpy(flows[i],image+flow_rva[i],flow_length[i]);g.flow[i]=(FpsFlowGuard){flow_rva[i],flow_length[i],flows[i]};}
    /* Clock owner thread, mode 1, pacing 0, and the timer object chain. */
    *(uint32_t *)(image+0xc7a45c)=77;*(uint32_t *)(image+0xc7a468)=1;*(uint32_t *)(image+0xc48d78)=0;
    *(uintptr_t *)(image+0xc7a460)=(uintptr_t)(image+TIMER);
    *(uintptr_t *)(image+TIMER+8)=(uintptr_t)(image+DATA);
    *(uintptr_t *)(image+TIMER+0x20)=(uintptr_t)(image+EVENT);
    *(void **)(image+EVENT)=HANDLE;INTERVAL=16666;
    memcpy(pristine,image,SIZE);
}
static int status(void){memset(&st,0xa5,sizeof(st));return fps_native_get_status(&st);}
static int is(FpsSessionPhase phase,FpsRequestOutcome outcome,uint64_t request,uint64_t completed,unsigned selected,unsigned effective){
    return status() && st.phase==phase && st.outcome==outcome && st.request_id==request && st.completed_id==completed &&
           st.selected_target==selected && st.effective_target==effective;
}
static void frame(void){now+=16;assert(owner_wait(HANDLE,0xffffffffu)==0);}
static int stock(void){return !memcmp(image+0xde081,g.timing,8);}
static uintptr_t jump(const uint8_t *p){
    uintptr_t target;static const uint8_t indirect[6]={0xff,0x25,0,0,0,0};
    assert(!memcmp(p,indirect,6));memcpy(&target,p+6,8);return target;
}
int main(void){
    build();uint64_t t;int32_t d;AotPatch hooks[13],hook;
    /* Unprepared: no selection, the display gate is open, no hooks. */
    assert(fps_native_set_selected_target(144,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_NO_CHECKPOINT);
    assert(fps_native_before_display_change()==1 && fps_native_hook_patches(hooks,13)==0 && !fps_native_get_status(&st));
    /* Preparation refuses any guard, flow, mode-call or cap difference. */
    assert(!fps_native_prepare(image,SIZE,0) && !fps_native_prepare(0,SIZE,&g) && !fps_native_prepare(image,0xc7a46b,&g));
    other_base=1;assert(!fps_native_prepare(image,SIZE,&g));other_base=0;
    for(unsigned c=0;c<10;c++){
        FpsPrivateGuards bad=g;uint8_t changed[150];
        memcpy(changed,flows[3],128);changed[127]^=1;
        if(c==0)bad.timing[7]^=1;
        if(c==1)bad.clock[0]^=1;
        if(c==2)bad.timestamp[3]^=1;
        if(c==3)bad.wait_call[5]^=1;
        if(c==4)bad.simulation_cap[0]^=1;
        if(c==5)bad.flow[3].bytes=changed;
        if(c==6)bad.flow[2].length=149;
        if(c==7)bad.flow[5].rva++;
        if(c==8)bad.mode_calls[11].expected[4]^=1;
        if(c==9)bad.mode_calls[0].rva++;
        assert(!fps_native_prepare(image,SIZE,&bad));
    }
    /* A mode call aimed elsewhere, or a cap other than 0.05, even when guarded. */
    image[mode_rva[3]+1]++;g.mode_calls[3].expected[1]++;assert(!fps_native_prepare(image,SIZE,&g));
    image[mode_rva[3]+1]--;g.mode_calls[3].expected[1]--;
    float cap=0.06f;memcpy(image+0xa8914c,&cap,4);memcpy(g.simulation_cap,&cap,4);assert(!fps_native_prepare(image,SIZE,&g));
    cap=0.05f;memcpy(image+0xa8914c,&cap,4);memcpy(g.simulation_cap,&cap,4);
    /* Preparation builds hooks but writes nothing to the image itself. */
    assert(fps_native_prepare(image,SIZE,&g) && !memcmp(image,pristine,POOL) && !fps_native_prepare(image,SIZE,&g));
    assert(is(FPS_SESSION_STOCK,FPS_REQUEST_NONE,0,0,60,60) && st.heartbeat_ms==now && !st.watchdog_stop_requested);
    assert(fps_native_hook_patches(hooks,12)==0 && fps_native_hook_patches(0,13)==0 && !fps_native_hook_patch(0));
    assert(fps_native_hook_patches(hooks,13)==13 && fps_native_hook_patch(&hook) && !memcmp(&hook,&hooks[0],sizeof(hook)));
    /* The Wait hook keeps its 6-byte indirect CALL, through a slot in the pool. */
    assert(hooks[0].rva==0xddf40 && hooks[0].length==6 && !memcmp(hooks[0].expected,g.wait_call,6));
    assert(hooks[0].replacement[0]==0xff && hooks[0].replacement[1]==0x15);
    memcpy(&d,hooks[0].replacement+2,4);const uint8_t *slot=image+0xddf46+d;
    assert(slot>=image+POOL && slot<image+SIZE);memcpy(&owner_wait,slot,sizeof(owner_wait));assert(owner_wait);
    /* Each mode call keeps CALL or tail-JMP and reaches the relay for its mode. */
    const uint8_t *relay[2]={0,0};
    for(unsigned i=0;i<12;i++){
        const AotPatch *p=&hooks[1+i];
        assert(p->rva==mode_rva[i] && p->length==5 && !memcmp(p->expected,g.mode_calls[i].expected,5) && p->replacement[0]==p->expected[0]);
        memcpy(&d,p->replacement+1,4);const uint8_t *r=image+mode_rva[i]+5+d;
        if(!relay[to30[i]])relay[to30[i]]=r;
        assert(r==relay[to30[i]] && r>=image+POOL);
    }
    assert(relay[0]!=relay[1] && jump(relay[0]) && jump(relay[1]) && jump(relay[0])!=jump(relay[1]));
    assert(aot_apply(image,SIZE,hooks,13)==AOT_OK);
    /* Nothing selected: the Wait passes through and timing stays stock. */
    frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_STOCK,FPS_REQUEST_NONE,0,0,60,60));
    assert(fps_native_watchdog_poll(10000)==FPS_WATCHDOG_INACTIVE);
    /* A high selection is confirmed by the next genuine owner Wait. */
    assert(fps_native_set_selected_target(144,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==1);
    assert(is(FPS_SESSION_PENDING,FPS_REQUEST_PENDING,1,0,144,60) && st.resume_policy==FPS_RESUME_WHEN_NATIVE_60);
    frame();assert(!stock() && INTERVAL==6944 && is(FPS_SESSION_ACTIVE,FPS_REQUEST_CONFIRMED,1,1,144,144));
    /* The emitted timing branch and thunk: mode 1 clamps to the stock 0.05 s
     * cap and continues at de126; otherwise the original bytes run and return
     * to de089. Flags are saved and restored on both paths. */
    const uint8_t *code=image+0xde081;
    assert(code[0]==0xe9 && code[5]==0x90 && code[6]==0x90 && code[7]==0x90);
    memcpy(&d,code+1,4);const uint8_t *thunk=code+5+d;
    static const uint8_t head[12]={0x9c,0x83,0x7b,0x58,0x01,0x75,0x17,0x9d,0xf3,0x0f,0x5d,0x05};
    assert(thunk>=image+POOL && !memcmp(thunk,head,12));
    memcpy(&d,thunk+12,4);assert(thunk+16+d==image+0xa8914c && jump(thunk+16)==(uintptr_t)(image+0xde126));
    assert(thunk+7+0x17==thunk+30 && thunk[30]==0x9d && !memcmp(thunk+31,g.timing,8) && jump(thunk+39)==(uintptr_t)(image+0xde089));
    /* Watchdog: only an ACTIVE heartbeat older than the stall requests a stop. */
    const unsigned long long beat=now;
    assert(fps_native_watchdog_poll(999)==FPS_WATCHDOG_BAD_ARGUMENT && fps_native_watchdog_poll(60001)==FPS_WATCHDOG_BAD_ARGUMENT);
    now=beat+9999;assert(fps_native_watchdog_poll(10000)==FPS_WATCHDOG_HEALTHY);
    now=beat+10000;assert(fps_native_watchdog_poll(10000)==FPS_WATCHDOG_STOP_REQUESTED && fps_native_watchdog_poll(1000)==FPS_WATCHDOG_STOP_REQUESTED);
    assert(status() && st.watchdog_stop_requested && st.heartbeat_ms==beat && st.phase==FPS_SESSION_ACTIVE && !stock());
    /* The returning owner restores stock and holds it: FAILED, and no later
     * Wait resumes the target while the stop stands. */
    frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_FAILED,FPS_REQUEST_FAILED,1,1,144,60));
    assert(st.last_result==FPS_DISABLED && st.watchdog_stop_requested && fps_native_watchdog_poll(10000)==FPS_WATCHDOG_INACTIVE);
    for(unsigned i=0;i<3;i++){frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_FAILED,FPS_REQUEST_FAILED,1,1,144,60));}
    /* Retry: a new explicit selection clears the stop and resumes. */
    assert(fps_native_set_selected_target(144,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==2);
    assert(is(FPS_SESSION_PENDING,FPS_REQUEST_PENDING,2,1,144,60) && !st.watchdog_stop_requested);
    frame();assert(!stock() && INTERVAL==6944 && is(FPS_SESSION_ACTIVE,FPS_REQUEST_CONFIRMED,2,2,144,144));
    /* Display gate: stock first (0 = rollback pending), then open (1). */
    assert(fps_native_before_display_change()==0 && status() && st.phase==FPS_SESSION_SUSPENDED);
    frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_SUSPENDED,FPS_REQUEST_CONFIRMED,2,2,144,60));
    assert(fps_native_before_display_change()==1);
    /* A selection made while the gate is held stays queued at stock until the
     * release; the next Wait then applies and confirms it. */
    assert(fps_native_set_selected_target(240,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==3);
    frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_SUSPENDED,FPS_REQUEST_PENDING,3,2,240,60));
    assert(fps_native_after_display_change()==FPS_OK && status() && st.phase==FPS_SESSION_PENDING);
    frame();assert(!stock() && INTERVAL==4166 && is(FPS_SESSION_ACTIVE,FPS_REQUEST_CONFIRMED,3,3,240,240));
    /* Stock 60: not confirmable while high timing is still owned; the Wait
     * restores it. Once stock, the menu poll confirms without a Wait. */
    assert(fps_native_set_selected_target(60,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==4 && fps_native_poll_owner()==FPS_DISABLED);
    assert(is(FPS_SESSION_PENDING,FPS_REQUEST_PENDING,4,3,60,240) && !stock());
    frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_STOCK,FPS_REQUEST_CONFIRMED,4,4,60,60));
    assert(fps_native_set_selected_target(60,FPS_HOLD_AFTER_NATIVE_MODE,&t)==FPS_OK && t==5 && fps_native_poll_owner()==FPS_OK);
    assert(is(FPS_SESSION_STOCK,FPS_REQUEST_CONFIRMED,5,5,60,60) && st.resume_policy==FPS_HOLD_AFTER_NATIVE_MODE);
    /* A foreign interval is a conflict, never confirmed; the hold keeps stock. */
    assert(fps_native_set_selected_target(60,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==6);
    INTERVAL=12345;assert(fps_native_poll_owner()==FPS_CONFLICT && is(FPS_SESSION_FAILED,FPS_REQUEST_FAILED,6,6,60,60));
    assert(st.last_result==FPS_CONFLICT);INTERVAL=16666;frame();assert(stock() && is(FPS_SESSION_FAILED,FPS_REQUEST_FAILED,6,6,60,60));
    /* Unlimited is interval 0, confirmed as target 0. */
    assert(fps_native_set_selected_target(0,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==7);
    frame();assert(!stock() && INTERVAL==0 && is(FPS_SESSION_ACTIVE,FPS_REQUEST_CONFIRMED,7,7,0,0));
    /* A fully restored write failure keeps the previous policy and holds it:
     * no retry at later Waits until a new selection. */
    assert(fps_native_set_selected_target(60,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==8);
    fail_timing_write=1;frame();fail_timing_write=0;
    assert(!stock() && INTERVAL==0 && is(FPS_SESSION_FAILED,FPS_REQUEST_FAILED,8,8,60,0) && st.last_result==FPS_WRITE_FAILED);
    frame();assert(!stock() && INTERVAL==0 && is(FPS_SESSION_FAILED,FPS_REQUEST_FAILED,8,8,60,0));
    assert(fps_native_set_selected_target(60,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==9);
    frame();assert(stock() && INTERVAL==16666 && is(FPS_SESSION_STOCK,FPS_REQUEST_CONFIRMED,9,9,60,60));
    assert(fps_native_set_selected_target(0,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_OK && t==10);
    frame();assert(!stock() && INTERVAL==0 && is(FPS_SESSION_ACTIVE,FPS_REQUEST_CONFIRMED,10,10,0,0));
    /* Refusals: bad arguments, and any call off the clock owner thread. */
    assert(fps_native_set_selected_target(144,(FpsResumePolicy)2,&t)==FPS_BAD_ARGUMENT);
    assert(fps_native_set_selected_target(61,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_BAD_ARGUMENT);
    assert(fps_native_set_selected_target(144,FPS_RESUME_WHEN_NATIVE_60,0)==FPS_BAD_ARGUMENT && !fps_native_get_status(0));
    assert(fps_native_begin_experiment(144,1000)==FPS_BAD_ARGUMENT);
    thread=78;
    assert(fps_native_set_selected_target(144,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_NO_CHECKPOINT && fps_native_poll_owner()==FPS_NO_CHECKPOINT);
    assert(fps_native_before_display_change()==-1 && fps_native_after_display_change()==FPS_NO_CHECKPOINT);
    assert(fps_native_request_stock()==FPS_NO_CHECKPOINT);
    thread=77;assert(is(FPS_SESSION_ACTIVE,FPS_REQUEST_CONFIRMED,10,10,0,0) && !stock());
    /* Owned timing bytes changed by anyone else: the process stops, and no
     * later Wait or request continues. */
    image[0xde086]^=1;
    if(!setjmp(stop)){frame();assert(!"changed owned bytes must stop");}
    assert(terminated==0x465053u && status() && st.phase==FPS_SESSION_FATAL && st.outcome==FPS_REQUEST_FAILED && st.last_result==FPS_FATAL_HELD);
    terminated=0;
    if(!setjmp(stop)){frame();assert(!"a Wait after a fatal stop must stop");}
    assert(terminated==0x465053u);
    assert(fps_native_set_selected_target(60,FPS_RESUME_WHEN_NATIVE_60,&t)==FPS_NO_CHECKPOINT);
    assert(fps_native_before_display_change()==-1 && fps_native_poll_owner()==FPS_NO_CHECKPOINT);
    free(pristine);free(image);
    puts("native backend checks passed: guards, emitted hooks/relays/thunk, select and confirm, watchdog stop hold and retry, display gate and queued selection, stock confirm, conflict, write-failure hold, fatal stop");
    return 0;
}
