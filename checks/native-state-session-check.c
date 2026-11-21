#include <assert.h>
#include "aot_native_fps_state.h"
/* Shipped AOT_FPS_SESSION variant: finish_apply runs the original once and never
 * persists. fps_menu.c clears applying and hands persistence to fps_commit.c. */
#ifndef AOT_FPS_SESSION
#error build with -DAOT_FPS_SESSION
#endif
static AotNativeFpsSession session;
static unsigned writes,restore_count,commit_count,finish_count;
static void original(void *menu){assert(menu==(void *)1);}
static void commit(void *menu){original(menu);commit_count++;}
static void restore(void *menu){original(menu);restore_count++;}
static int unchanged(void *menu){original(menu);return 1;}
static uintptr_t recovered(void *menu){assert(menu==(void *)1);finish_count++;aot_native_fps_restore(&session,restore);aot_native_fps_commit(&session,commit);return 1;}
static uintptr_t success(void *menu){original(menu);finish_count++;return 3;}
AotSettingsResult aot_settings_load(const uint16_t *path,unsigned *target){(void)path;*target=60;return AOT_SETTINGS_MISSING;}
AotSettingsResult aot_fps_apply_persist(AotFpsState *s,int okay,const uint16_t *path){(void)s;(void)okay;(void)path;writes++;return AOT_SETTINGS_OK;}
int main(void){
 session.menu=(void *)1;aot_native_fps_load(&session,original);assert(session.last_error==AOT_SETTINGS_OK && !writes);
 aot_native_fps_capture(&session,original);assert(aot_native_fps_unchanged(&session,unchanged));
 /* Display recovery re-enters restore and commit inside the original Apply. */
 session.fps.pending=120;aot_native_fps_commit(&session,commit);assert(session.fps.applying && !session.display_restored);
 assert(aot_native_fps_finish_apply(&session,recovered)==1 && finish_count==1 && !writes);
 assert(session.fps.applying && session.display_restored && session.fps.pending==60 && restore_count==1 && commit_count==2);
 /* The menu clears applying after handing the ticket; a fresh commit resets recovery. */
 session.fps.applying=0;session.fps.pending=144;aot_native_fps_commit(&session,commit);assert(session.fps.applying && !session.display_restored);
 assert(aot_native_fps_finish_apply(&session,success)==3 && finish_count==2 && !writes);
 assert(session.fps.applying && !session.display_restored && session.fps.pending==144 && session.fps.committed==60);
 return 0;
}
