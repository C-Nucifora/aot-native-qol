#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_backend.h"
#include "fps_session_private_guards.h"
#include "aot_fps_session.h"
#include "aot_settings_io.h"
/* src/fps_session.c, the shipped session glue, over the unchanged backend that
 * tools/check_portable.sh copies beside SYNTHETIC guard values it writes. Built
 * without AOT_FPS_TIMING, so the timing permits are not covered here. The
 * watchdog thread is not started; its poll is called directly. */
typedef struct {void *base,*allocation;uint32_t allocation_protect,pad;size_t size;uint32_t state,protect,type,pad2;} FpsMemoryInfo;
#define SIZE 0x1000000u
#define TIMER 0xfc0000u
#define DATA 0xfc0100u
#define EVENT 0xfc0200u
#define POOL 0xfd0000u
#define HANDLE ((void *)(uintptr_t)0x5151)
#define SELF ((void *)(uintptr_t)0x40)
static uint8_t *image;
static unsigned long thread=77,terminated,wait_result,module_length;
static unsigned long long now=5000000;
static unsigned pool,supported=1,fail_log,fail_pin,threads,loads,stores,stored;
static AotSettingsResult load_result=AOT_SETTINGS_OK;
static const char *module_name="C:\\g\\aot.asi";
static char log_text[1<<17];
static size_t log_size;
static uint16_t log_path[1024],load_path[1024],store_path[1024];
static jmp_buf stop;
static unsigned long (*owner_wait)(void *,unsigned long);
static void copy(uint16_t *d,const uint16_t *s){size_t i=0;while(i<1023 && s[i]){d[i]=s[i];i++;}d[i]=0;}
unsigned long GetCurrentThreadId(void){return thread;}
unsigned long long GetTickCount64(void){return now;}
unsigned long WaitForSingleObject(void *h,unsigned long t){(void)h;(void)t;return wait_result;}
void *GetCurrentProcess(void){return (void *)(intptr_t)-1;}
int TerminateProcess(void *p,unsigned int code){assert(p==(void *)(intptr_t)-1);terminated=code;longjmp(stop,1);}
void *GetModuleHandleW(const uint16_t *name){assert(!name);return image;}
size_t VirtualQuery(const void *p,FpsMemoryInfo *m,size_t n){
    assert(n==sizeof(*m));
    if((const uint8_t *)p<image || (const uint8_t *)p>=image+SIZE)return 0;
    *m=(FpsMemoryInfo){image,image,0x40,0,SIZE,0x1000,0x40,0x1000000,0};return sizeof(*m);
}
int VirtualProtect(void *p,size_t n,unsigned long f,unsigned long *old){(void)p;(void)n;(void)f;*old=0x20;return 1;}
int FlushInstructionCache(void *h,const void *p,size_t n){(void)h;(void)p;(void)n;return 1;}
void *VirtualAlloc(void *p,size_t n,unsigned long t,unsigned long f){(void)p;(void)t;(void)f;assert(n<=0x100 && pool<0x100);return image+POOL+0x100*pool++;}
int VirtualFree(void *p,size_t n,unsigned long t){(void)p;(void)n;(void)t;assert(!"retained allocations are never freed");return 0;}
void OutputDebugStringA(const char *s){(void)s;}
/* The session opens only its append-only log, sharing reads and writes. */
void *CreateFileW(const uint16_t *path,unsigned long access,unsigned long share,void *s,unsigned long mode,unsigned long flags,void *t){
    assert(access==4 && share==3 && !s && mode==4 && flags==0x80 && !t);copy(log_path,path);
    return fail_log?(void *)(intptr_t)-1:(void *)0x10;
}
int WriteFile(void *f,const void *p,unsigned long n,unsigned long *wrote,void *o){
    assert(f==(void *)0x10 && !o && log_size+n<sizeof(log_text));
    memcpy(log_text+log_size,p,n);log_size+=n;log_text[log_size]=0;*wrote=n;return 1;
}
int CloseHandle(void *h){assert(h==(void *)0x30);return 1;}
unsigned long GetModuleFileNameW(void *m,uint16_t *out,unsigned long capacity){
    assert(m==SELF && capacity==1024);size_t i=0;
    for(;module_name[i];i++)out[i]=(uint8_t)module_name[i];
    out[i]=0;return module_length?module_length:(unsigned long)i;
}
int GetModuleHandleExW(unsigned long flags,const uint16_t *address,void **pin){
    assert(flags==5 && address==(const uint16_t *)(uintptr_t)&aot_fps_session_start);
    if(fail_pin)return 0;*pin=(void *)0x20;return 1;
}
void *CreateThread(void *a,size_t b,unsigned long (*fn)(void *),void *arg,unsigned long c,unsigned long *id){
    assert(!a && !b && fn && !arg && !c && !id);threads++;return (void *)0x30;
}
void Sleep(unsigned long ms){(void)ms;assert(!"the watchdog thread is not run here");}
int aot_supported_executable(void){return (int)supported;}
AotSettingsResult aot_settings_load(const uint16_t *path,unsigned *fps){
    copy(load_path,path);loads++;if(load_result==AOT_SETTINGS_OK)*fps=144;return load_result;
}
AotSettingsResult aot_settings_store(const uint16_t *path,unsigned fps){copy(store_path,path);stores++;stored=fps;return AOT_SETTINGS_OK;}
static void build(void){
    image=aligned_alloc(4096,SIZE);assert(image);memset(image,0,SIZE);
    const FpsPrivateGuards *g=&fps_private_guards;
    for(unsigned i=0;i<6;i++)memcpy(image+g->flow[i].rva,g->flow[i].bytes,g->flow[i].length);
    for(unsigned i=0;i<12;i++)memcpy(image+g->mode_calls[i].rva,g->mode_calls[i].expected,5);
    memcpy(image+0xde081,g->timing,8);memcpy(image+0xde04d,g->clock,5);memcpy(image+0xde06b,g->timestamp,4);
    memcpy(image+0xddf40,g->wait_call,6);memcpy(image+0xa8914c,g->simulation_cap,4);
    *(uint32_t *)(image+0xc7a45c)=77;*(uint32_t *)(image+0xc7a468)=1;*(uint32_t *)(image+0xc48d78)=0;
    *(uintptr_t *)(image+0xc7a460)=(uintptr_t)(image+TIMER);
    *(uintptr_t *)(image+TIMER+8)=(uintptr_t)(image+DATA);
    *(uintptr_t *)(image+TIMER+0x20)=(uintptr_t)(image+EVENT);
    *(void **)(image+EVENT)=HANDLE;*(uint32_t *)(image+DATA+16)=16666;
}
static uint32_t interval(void){return *(volatile uint32_t *)(image+DATA+16);}
static int stock(void){return !memcmp(image+0xde081,fps_private_guards.timing,8);}
static int wide_is(const uint16_t *w,const char *s){size_t i=0;for(;s[i];i++)if(w[i]!=(uint8_t)s[i])return 0;return !w[i];}
static unsigned logged(const char *text){unsigned c=0;for(const char *p=log_text;(p=strstr(p,text));p++)c++;return c;}
static void frame(void){now+=16;assert(owner_wait(HANDLE,0xffffffffu)==0);}
int main(int argc,char **argv){
    build();uint64_t t,t2;int32_t d;AotFpsMenuError e;FpsSessionStatus st;
    /* Variants run by the script: a saved target that is missing or refused. */
    if(argc>1)load_result=!strcmp(argv[1],"missing")?AOT_SETTINGS_MISSING:AOT_SETTINGS_INVALID;
    /* Nothing is accepted before a successful start. */
    assert(!aot_fps_session_select(144,&t) && aot_fps_session_outcome(1)==-1 && !aot_fps_session_queued(1));
    assert(!aot_fps_session_display_ready());
    /* Start refuses an unsupported image, an unusable module path, a log that
     * cannot be opened, a failed pin, or any guard difference. */
    assert(aot_fps_session_start(0)==AOT_SIGNATURE_MISMATCH);
    supported=0;assert(aot_fps_session_start(SELF)==AOT_SIGNATURE_MISMATCH && !log_size);supported=1;
    module_length=1024;assert(aot_fps_session_start(SELF)==AOT_BAD_RANGE);module_length=0;
    module_name="aot.asi";assert(aot_fps_session_start(SELF)==AOT_BAD_RANGE);module_name="C:\\g\\aot.asi";
    fail_log=1;assert(aot_fps_session_start(SELF)==AOT_BAD_RANGE && !log_size);fail_log=0;
    fail_pin=1;assert(aot_fps_session_start(SELF)==AOT_PROTECTION_FAILED);fail_pin=0;
    image[0xde081]^=1;assert(aot_fps_session_start(SELF)==AOT_SIGNATURE_MISMATCH);image[0xde081]^=1;
    assert(!threads && !image[0xddf40] && !aot_fps_session_select(144,&t));
    /* Start arms all 13 hooks; the launch line carries the full 64-bit tick. */
    log_size=0;log_text[0]=0;now=0x100000000ull+5000u;
    assert(aot_fps_session_start(SELF)==AOT_OK && threads==1 && wide_is(log_path,"C:\\g\\aot-fps-session.log"));
    assert(logged("NEW LAUNCH; native menu session; starts stock60; no hotkey/expiry 4294972296\r\n")==1);
    assert(logged("all13 hooks armed; waiting actual owner checkpoint; default 60\r\n")==1);
    assert(image[0xddf40]==0xff && image[0xddf41]==0x15 && aot_fps_session_start(SELF)==AOT_SIGNATURE_MISMATCH);
    memcpy(&d,image+0xddf42,4);memcpy(&owner_wait,image+0xddf46+d,sizeof(owner_wait));assert(owner_wait);
    /* Only a genuine owner Wait (INFINITE, signalled, clock thread) runs the
     * owner events. The first loads the saved target and applies it. */
    now+=16;assert(owner_wait(HANDLE,100)==0 && !loads);
    wait_result=0x102;now+=16;assert(owner_wait(HANDLE,0xffffffffu)==0x102 && !loads);wait_result=0;
    thread=78;frame();thread=77;assert(!loads);
    frame();assert(loads==1 && wide_is(load_path,"C:\\g\\aot-native-fps.cfg"));
    if(argc>1){
        /* Missing queues stock 60 quietly; a refused file is logged first. */
        assert(logged("persisted selection refused; retaining stock60 2\r\n")==(load_result==AOT_SETTINGS_INVALID));
        assert(logged("persisted selection queued;0 means Unlimited 60\r\n")==1 && stock() && interval()==16666);
        assert(fps_native_get_status(&st) && st.phase==FPS_SESSION_STOCK && st.outcome==FPS_REQUEST_CONFIRMED && st.selected_target==60);
        printf("session check variant passed: saved target %s, stock 60 queued\n",argv[1]);free(image);return 0;
    }
    assert(logged("persisted selection queued;0 means Unlimited 144\r\n")==1 && !stock() && interval()==6944);
    assert(fps_native_get_status(&st) && st.phase==FPS_SESSION_ACTIVE && st.outcome==FPS_REQUEST_CONFIRMED && st.effective_target==144);
    frame();assert(loads==1);
    /* Menu tickets: pending until the owner applies them; others never match. */
    assert(aot_fps_session_select(240,&t) && logged("menu selection queued;0 means Unlimited 240\r\n")==1);
    assert(aot_fps_session_queued(t) && !aot_fps_session_outcome(t) && aot_fps_session_outcome(t-1)==-1);
    assert(aot_fps_session_outcome(0)==-1 && !aot_fps_session_queued(0) && !aot_fps_session_queued(t-1) && !aot_fps_session_queued(t+1));
    frame();assert(aot_fps_session_outcome(t)==1 && aot_fps_session_queued(t) && interval()==4166);
    assert(!aot_fps_session_select(61,&t2) && !aot_fps_session_select(144,0));
    /* A deferred commit is polled only from the owner's Wait and stored once
     * its ticket is confirmed. */
    static const uint16_t cfg[]={'C',':','\\','g','\\','a','.','c','f','g',0};
    assert(aot_fps_session_select(120,&t2) && aot_fps_session_defer(t2,120,240,cfg,1));
    frame();assert(!stores && aot_fps_session_commit_busy() && aot_fps_session_outcome(t2)==1 && !stores);
    frame();assert(stores==1 && stored==120 && wide_is(store_path,"C:\\g\\a.cfg") && !aot_fps_session_commit_busy());
    /* A watchdog stop: the owner restores stock and holds it, Options gets
     * one Retry notice per stop, and Retry resumes the target. */
    now+=10000;assert(fps_native_watchdog_poll(10000)==FPS_WATCHDOG_STOP_REQUESTED);
    frame();assert(stock() && interval()==16666 && !logged("watchdog stop holds stock60"));
    assert(aot_fps_session_outcome(t2)==-1 && !aot_fps_session_queued(t2));
    frame();assert(logged("watchdog stop holds stock60; Options offers Retry;0 means Unlimited 120\r\n")==1);
    frame();frame();assert(logged("watchdog stop holds stock60")==1 && stock());
    assert(aot_fps_session_take_error(&e) && e.error==AOT_SETTINGS_RUNTIME_ERROR && e.requested_target==120 && e.retained_target==60);
    /* Declining Retry: the stop still holds, and it is not reported again. */
    frame();frame();assert(logged("watchdog stop holds stock60")==1 && !aot_fps_session_take_error(&e) && stock());
    assert(aot_fps_session_select(120,&t));frame();assert(aot_fps_session_outcome(t)==1 && interval()==8333);
    now+=10000;assert(fps_native_watchdog_poll(10000)==FPS_WATCHDOG_STOP_REQUESTED);frame();frame();
    assert(logged("watchdog stop holds stock60")==2 && aot_fps_session_take_error(&e) && e.requested_target==120);
    assert(aot_fps_session_select(0,&t));frame();assert(aot_fps_session_outcome(t)==1 && interval()==0);
    /* Display gate: 0 while high timing is owned, 1 once the Wait restored
     * stock; the release resumes the target at the next Wait. */
    assert(aot_fps_session_display_ready()==0);frame();assert(stock() && aot_fps_session_display_ready()==1);
    aot_fps_session_display_finished();frame();assert(!stock() && interval()==0);
    /* Off the owner thread the gate is a fail-stop with its reason logged. */
    thread=78;
    if(!setjmp(stop)){(void)aot_fps_session_display_ready();assert(!"off-thread gate must stop");}
    assert(terminated==0xa074f101u && logged("FATAL session ownership/rollback; process stop, no off-thread restore 5\r\n")==1);
    terminated=0;
    if(!setjmp(stop)){aot_fps_session_display_finished();assert(!"off-thread release must stop");}
    assert(terminated==0xa074f101u && logged("FATAL session ownership/rollback; process stop, no off-thread restore 6\r\n")==1);
    thread=77;assert(!stock());
    /* A backend fatal stop is logged with an owner snapshot before the process
     * stops, and a FATAL status seen later is a fail-stop as well. */
    image[0xde086]^=1;terminated=0;
    if(!setjmp(stop)){frame();assert(!"changed owned bytes must stop");}
    assert(terminated==0x465053u && logged("backend fatal; stopping without off-thread restoration 4608083\r\n")==1);
    assert(logged("diagnostic reason 100\r\n")==1 && logged("diagnostic runtime_fatal 1\r\n")==1);
    terminated=0;
    if(!setjmp(stop)){(void)aot_fps_session_outcome(t);assert(!"a FATAL status must stop");}
    assert(terminated==0xa074f101u && logged("FATAL session ownership/rollback; process stop, no off-thread restore 4\r\n")==1);
    free(image);
    puts("session checks passed: start refusals and arming, 64-bit launch tick, owner-Wait gating, saved target, tickets, commit polling, watchdog Retry notice, display gate, fail-stops");
    return 0;
}
