#include <assert.h>
#include <setjmp.h>
#include <string.h>
#include "aot_fps_session.h"
#include "aot_fps_capabilities.h"
static uint64_t current;
static unsigned selected,stored,stores,stop_reason,stop_expected;
static int outcome,store_fail,queued=1,select_fail;
static const uint16_t *store_path;
static jmp_buf stop;
static uint16_t text[1001],copied[1001];
static int same(const uint16_t *a,const uint16_t *b){size_t i=0;while(a[i] && a[i]==b[i])i++;return a[i]==b[i];}
static uint16_t *widen(const char *s){size_t i=0;for(;s[i];i++)text[i]=(uint8_t)s[i];text[i]=0;return text;}
int aot_fps_session_queued(uint64_t ticket){return queued && ticket==current;}
int aot_fps_session_select(unsigned target,uint64_t *ticket){selected=target;if(select_fail)return 0;*ticket=++current;outcome=0;return 1;}
int aot_fps_session_outcome(uint64_t ticket){return ticket==current?outcome:-1;}
_Noreturn void aot_fps_session_fail(void){assert(!"unexpected rollback failure");__builtin_trap();}
/* Fail-stops abort the check unless a case expects one; then it is recorded. */
_Noreturn void aot_fps_session_fail_reason(unsigned reason){
 if(!stop_expected)aot_fps_session_fail();
 stop_expected=0;stop_reason=reason;longjmp(stop,1);
}
AotSettingsResult aot_settings_store(const uint16_t *path,unsigned target){
 assert(store_path?same(path,store_path):path[0]=='C'&&path[1]==':'&&path[2]=='\\'&&path[3]=='a'&&path[4]==0);
 stores++;if(store_fail)return AOT_SETTINGS_IO_ERROR;stored=target;return AOT_SETTINGS_OK;
}
int main(void){
 uint16_t path[]={'C',':','\\','a',0};AotFpsMenuError e;
 current=1;assert(aot_fps_session_defer(current,0,60,path,1));path[3]='z';
 assert(aot_fps_session_commit_busy());aot_fps_session_commit_poll();assert(!stores);
 outcome=1;aot_fps_session_commit_poll();assert(stores==1&&stored==0&&!aot_fps_session_commit_busy());
 path[3]='a';current++;outcome=0;assert(aot_fps_session_defer(current,240,0,path,1));
 /* New explicit selection replaces an unconfirmed prior ticket. */
 current++;assert(aot_fps_session_defer(current,144,0,path,1));outcome=1;aot_fps_session_commit_poll();assert(stored==144&&stores==2);
 current++;outcome=0;assert(aot_fps_session_defer(current,240,144,path,1));
 store_fail=1;outcome=1;aot_fps_session_commit_poll();assert(stores==3&&selected==144&&aot_fps_session_commit_busy());
 assert(!aot_fps_session_take_error(&e));aot_fps_session_commit_poll();assert(!aot_fps_session_take_error(&e));
 outcome=1;aot_fps_session_commit_poll();assert(!aot_fps_session_commit_busy()&&aot_fps_session_take_error(&e));
 assert(e.error==AOT_SETTINGS_IO_ERROR&&e.requested_target==240&&e.retained_target==144&&!aot_fps_session_take_error(&e));
 store_fail=0;current++;outcome=0;assert(aot_fps_session_defer(current,90,144,path,1));
 outcome=-1;aot_fps_session_commit_poll();assert(selected==144&&stores==3);outcome=1;aot_fps_session_commit_poll();
 assert(aot_fps_session_take_error(&e)&&e.error==AOT_SETTINGS_RUNTIME_ERROR);
 /* Native display recovery confirms retained policy but never rewrites config. */
 current++;outcome=1;assert(aot_fps_session_defer(current,144,144,path,0));aot_fps_session_commit_poll();assert(stores==3);
 queued=0;assert(!aot_fps_session_defer(current,240,144,path,1)&&!aot_fps_session_commit_busy());
 /* Watchdog-stop notice shares the slot: never replaces a pending error or
  * runs beside a commit job, which reports its own outcome. */
 assert(aot_fps_session_defer_error(AOT_SETTINGS_RUNTIME_ERROR,0,60)&&!aot_fps_session_defer_error(AOT_SETTINGS_IO_ERROR,144,0));
 assert(aot_fps_session_take_error(&e)&&e.error==AOT_SETTINGS_RUNTIME_ERROR&&e.requested_target==0&&e.retained_target==60);
 queued=1;current++;outcome=0;assert(aot_fps_session_defer(current,144,0,path,1)&&!aot_fps_session_defer_error(AOT_SETTINGS_RUNTIME_ERROR,0,60));
 outcome=1;aot_fps_session_commit_poll();assert(stores==4&&stored==144&&!aot_fps_session_take_error(&e));
 assert(!aot_fps_session_defer_error(AOT_SETTINGS_RUNTIME_ERROR,1,60)&&!aot_fps_session_take_error(&e));
 assert(aot_fps_session_defer_error(AOT_SETTINGS_IO_ERROR,144,60)&&!aot_fps_session_take_error(0));
 assert(aot_fps_session_take_error(&e)&&e.error==AOT_SETTINGS_IO_ERROR&&!aot_fps_session_take_error(&e));
 /* A rollback job reports its error only after the retained target confirms,
  * and never writes the config. Invalid or stale requests are refused. */
 current++;outcome=0;
 assert(!aot_fps_session_defer_rollback(0,240,144,AOT_SETTINGS_IO_ERROR)&&!aot_fps_session_defer_rollback(current,61,144,AOT_SETTINGS_IO_ERROR));
 assert(!aot_fps_session_defer_rollback(current,240,61,AOT_SETTINGS_IO_ERROR)&&!aot_fps_session_defer_rollback(current+1,240,144,AOT_SETTINGS_IO_ERROR));
 assert(!aot_fps_session_commit_busy()&&aot_fps_session_defer_rollback(current,240,144,AOT_SETTINGS_IO_ERROR));
 aot_fps_session_commit_poll();assert(aot_fps_session_commit_busy()&&!aot_fps_session_take_error(&e));
 outcome=1;aot_fps_session_commit_poll();assert(!aot_fps_session_commit_busy()&&stores==4);
 assert(aot_fps_session_take_error(&e)&&e.error==AOT_SETTINGS_IO_ERROR&&e.requested_target==240&&e.retained_target==144);
 /* A rollback that fails or is superseded is a fail-stop, never a silent hold. */
 current++;outcome=0;assert(aot_fps_session_defer_rollback(current,240,144,AOT_SETTINGS_RUNTIME_ERROR));
 outcome=-1;stop_expected=1;
 if(!setjmp(stop)){aot_fps_session_commit_poll();assert(!"rollback failure must stop");}
 assert(stop_reason==AOT_FPS_FAIL_COMMIT_ROLLBACK&&stores==4);
 outcome=1;aot_fps_session_commit_poll();assert(aot_fps_session_take_error(&e)&&!aot_fps_session_commit_busy());
 /* So is a retained target that cannot even be requested. */
 current++;outcome=0;assert(aot_fps_session_defer(current,240,144,path,1));
 outcome=-1;select_fail=1;stop_expected=1;
 if(!setjmp(stop)){aot_fps_session_commit_poll();assert(!"refused rollback request must stop");}
 assert(stop_reason==AOT_FPS_FAIL_COMMIT_REQUEST&&selected==144&&stores==4);
 select_fail=0;aot_fps_session_commit_poll();assert(selected==144&&aot_fps_session_commit_busy());
 outcome=1;aot_fps_session_commit_poll();assert(aot_fps_session_take_error(&e)&&e.error==AOT_SETTINGS_RUNTIME_ERROR);
 /* A refused display-recovery confirmation also rolls back and reports. */
 current++;outcome=0;assert(aot_fps_session_defer(current,144,144,path,0));
 outcome=-1;aot_fps_session_commit_poll();assert(selected==144&&aot_fps_session_commit_busy()&&stores==4);
 outcome=1;aot_fps_session_commit_poll();assert(aot_fps_session_take_error(&e)&&e.error==AOT_SETTINGS_RUNTIME_ERROR&&stores==4);
 /* Only absolute drive or UNC paths under 1000 characters are accepted; a
  * refused request leaves the pending job untouched. */
 current++;outcome=0;assert(aot_fps_session_defer(current,144,0,path,1));
 const char *refused[5]={"a.cfg","C:a.cfg","\\a.cfg","C:",""};
 for(unsigned i=0;i<5;i++)assert(!aot_fps_session_defer(current,240,144,widen(refused[i]),1));
 assert(!aot_fps_session_defer(current,240,144,0,1)&&!aot_fps_session_defer(0,240,144,path,1));
 assert(!aot_fps_session_defer(current,61,144,path,1)&&!aot_fps_session_defer(current,240,61,path,1));
 text[0]='C';text[1]=':';text[2]='\\';for(unsigned i=3;i<1000;i++)text[i]='a';text[1000]=0;
 assert(!aot_fps_session_defer(current,240,144,text,1));
 outcome=1;aot_fps_session_commit_poll();assert(stores==5&&stored==144&&!aot_fps_session_commit_busy());
 /* The longest path and a UNC path are copied whole: the caller's buffer may
  * change or disappear before the job stores. */
 text[999]=0;memcpy(copied,text,sizeof(copied));
 current++;outcome=0;assert(aot_fps_session_defer(current,90,144,text,1));
 text[0]='D';text[998]='z';store_path=copied;outcome=1;aot_fps_session_commit_poll();assert(stores==6&&stored==90);
 widen("\\\\server\\share\\a.cfg");memcpy(copied,text,sizeof(copied));
 current++;outcome=0;assert(aot_fps_session_defer(current,165,144,text,1));
 widen("C:\\other.cfg");outcome=1;aot_fps_session_commit_poll();assert(stores==7&&stored==165);
 store_path=0;
 return 0;
}
