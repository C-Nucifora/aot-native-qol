#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "aot_settings_io.h"
#include "aot_sidecar.h"
static int exists,held,fail_write,fail_flush,fail_close,fail_move,temp_owned,fail_read;
static unsigned long error,open_error;
static unsigned opens;
static const char *read_data="version=1\nfps=60\n";
static char published[64];
static uint16_t opened[1100],created[1100],moved_from[1100],moved_to[1100],wide[1001],unterminated[1000];
static void copy(uint16_t *d,const uint16_t *s){size_t i=0;while(i<1099 && s[i]){d[i]=s[i];i++;}d[i]=0;}
static int same(const uint16_t *a,const uint16_t *b){size_t i=0;while(a[i] && a[i]==b[i])i++;return a[i]==b[i];}
static int is_temp(const uint16_t *t,const uint16_t *p){
 size_t i=0;while(p[i] && t[i]==p[i])i++;
 return !p[i] && t[i]=='.' && t[i+1]=='t' && t[i+2]=='m' && t[i+3]=='p' && !t[i+4];
}
static const uint16_t *widen(const char *s){size_t i=0;for(;s[i];i++)wide[i]=(uint8_t)s[i];wide[i]=0;return wide;}
void *CreateFileW(const uint16_t *p,unsigned long access,unsigned long share,void *s,unsigned long mode,unsigned long flags,void *t) {
 /* Reads share only reads; the temporary is created new with no sharing. */
 assert(mode==1?access==0x40000000u && !share:mode==3 && access==0x80000000u && share==1);
 assert(!s && flags==0x80 && !t);opens++;
 if(mode==1){copy(created,p);if(exists){error=80;return (void *)-1;}temp_owned=1;return (void *)1;}
 copy(opened,p);if(open_error){error=open_error;return (void *)-1;}
 return (void *)2;
}
int ReadFile(void *f,void *p,unsigned long n,unsigned long *bytes,void *o) {
 (void)f;(void)o;if(fail_read)return 0;size_t len=strlen(read_data);if(len>n)len=n;memcpy(p,read_data,len);*bytes=len;return 1;
}
int WriteFile(void *f,const void *p,unsigned long n,unsigned long *bytes,void *o) {
 (void)f;(void)o;*bytes=fail_write?n-1:n;memcpy(published,p,*bytes);published[*bytes]=0;return 1;
}
int FlushFileBuffers(void *f){(void)f;return !fail_flush;}
int CloseHandle(void *f){(void)f;return !fail_close;}
/* exists: a foreign temporary; held: another writer still has it open. */
int DeleteFileW(const uint16_t *p){(void)p;if(exists){if(held){error=32;return 0;}exists=0;return 1;}assert(temp_owned);temp_owned=0;return 1;}
int MoveFileExW(const uint16_t *a,const uint16_t *b,unsigned long flags){copy(moved_from,a);copy(moved_to,b);assert(flags==9);if(fail_move)return 0;temp_owned=0;return 1;}
unsigned long GetLastError(void){return error;}
int main(void){
 const uint16_t path[]={'C',':','\\','a',0};unsigned fps=99;
 assert(aot_settings_load(path,&fps)==AOT_SETTINGS_OK && fps==60);
 read_data="version=1\nfps=60\ntrailing";assert(aot_settings_load(path,&fps)==AOT_SETTINGS_INVALID);
 const unsigned targets[]={60,90,120,144,165,240,0};
 for(unsigned i=0;i<7;i++){
  char expected[64];snprintf(expected,sizeof(expected),"version=1\nfps=%u\n",targets[i]);
  assert(aot_settings_store(path,targets[i])==AOT_SETTINGS_OK && !strcmp(published,expected));
  read_data=expected;fps=17;
  assert(aot_settings_load(path,&fps)==AOT_SETTINGS_OK && fps==targets[i]);
  AotFpsState selected;aot_fps_open(&selected,targets[i]);assert(selected.pending==targets[i]);
  aot_fps_defaults(&selected);assert(selected.pending==60);aot_fps_cancel(&selected);assert(selected.pending==targets[i]);
 }
 const char *invalid[]={"version=1\nfps=61\n","version=1\nfps=241\n","version=1\nfps=060\n","version=1\nfps=240\nextra","version=1\nfps=240","version=1\nfps=\n","version=1\r\nfps=0\r\n"};
 for(unsigned i=0;i<7;i++){read_data=invalid[i];fps=17;assert(aot_settings_load(path,&fps)==AOT_SETTINGS_INVALID && fps==17);}
 assert(aot_settings_store(path,241)==AOT_SETTINGS_INVALID);
 assert(aot_settings_store(path,60)==AOT_SETTINGS_OK && !strcmp(published,"version=1\nfps=60\n"));
 /* A crash-left temporary is replaced once; one held open by a writer is refused. */
 exists=1;published[0]=0;assert(aot_settings_store(path,60)==AOT_SETTINGS_OK && !strcmp(published,"version=1\nfps=60\n") && !exists && !temp_owned);
 exists=held=1;assert(aot_settings_store(path,60)==AOT_SETTINGS_IO_ERROR && exists && !temp_owned);exists=held=0;
 for(int i=0;i<4;i++){
 fail_write=i==0;fail_flush=i==1;fail_close=i==2;fail_move=i==3;
 assert(aot_settings_store(path,60)==AOT_SETTINGS_IO_ERROR && !temp_owned);
 }
 fail_write=fail_flush=fail_close=0;
 /* Pending differs from committed, so commit, rollback and cancel are distinguishable. */
 AotFpsState state;aot_fps_open(&state,60);state.pending=144;aot_fps_apply_begin(&state);
 assert(aot_fps_apply_persist(&state,1,path)==AOT_SETTINGS_IO_ERROR && state.committed==60 && state.pending==60 && !state.applying);
 fail_move=0;published[0]=0;state.pending=144;aot_fps_apply_begin(&state);
 assert(aot_fps_apply_persist(&state,1,path)==AOT_SETTINGS_OK && !state.applying && state.committed==144 && state.pending==144 && !strcmp(published,"version=1\nfps=144\n"));
 exists=held=1;state.pending=90;aot_fps_apply_begin(&state);
 assert(aot_fps_apply_persist(&state,0,path)==AOT_SETTINGS_OK && state.committed==144 && state.pending==144 && !state.applying);exists=held=0;
 for(int phase=1;phase<=5;phase++){
  AotSidecar s={0};void *widget=0;assert(aot_sidecar_allocate(&s,(void *)42));
  for(int next=2;next<=phase;next++)assert(aot_sidecar_advance(&s,(AotSidecarPhase)next));
  if(phase==5){assert(!aot_sidecar_take_cleanup(&s,&widget));aot_sidecar_main_cleared(&s);}
  unsigned action=aot_sidecar_take_cleanup(&s,&widget);assert(widget==(void *)42);
  assert(action==(phase==1?AOT_SIDECAR_FREE_RAW:phase==2?AOT_SIDECAR_DELETE:AOT_SIDECAR_CLEANUP|AOT_SIDECAR_DELETE));
  assert(!aot_sidecar_take_cleanup(&s,&widget));
 }
 /* Load: a missing file or directory is MISSING; any other open, read or
  * close failure is IO_ERROR. fps changes only on success. */
 read_data="version=1\nfps=144\n";
 const unsigned long open_errors[5]={2,3,5,32,1};
 for(unsigned i=0;i<5;i++){
  open_error=open_errors[i];fps=17;
  assert(aot_settings_load(path,&fps)==(i<2?AOT_SETTINGS_MISSING:AOT_SETTINGS_IO_ERROR) && fps==17 && same(opened,path));
 }
 open_error=0;fail_read=1;assert(aot_settings_load(path,&fps)==AOT_SETTINGS_IO_ERROR && fps==17);
 fail_read=0;fail_close=1;assert(aot_settings_load(path,&fps)==AOT_SETTINGS_IO_ERROR && fps==17);
 fail_close=0;assert(aot_settings_load(path,0)==AOT_SETTINGS_INVALID && aot_settings_load(path,&fps)==AOT_SETTINGS_OK && fps==144);
 /* Only absolute drive or UNC paths; anything else is refused before any
  * file is opened, as is an unsupported target. */
 const char *refused[7]={"a.cfg","\\a.cfg","C:a.cfg","C:","/a.cfg","","\\\\"};
 unsigned before=opens;
 for(unsigned i=0;i<7;i++){
  fps=17;assert(aot_settings_load(widen(refused[i]),&fps)==AOT_SETTINGS_INVALID && aot_settings_store(wide,60)==AOT_SETTINGS_INVALID);
  assert(opens==before && fps==17);
 }
 assert(aot_settings_load(0,&fps)==AOT_SETTINGS_INVALID && aot_settings_store(0,60)==AOT_SETTINGS_INVALID);
 assert(aot_settings_store(path,61)==AOT_SETTINGS_INVALID && aot_settings_store(path,1)==AOT_SETTINGS_INVALID && opens==before);
 /* Forward slashes and UNC paths work; the temporary is the path plus ".tmp". */
 const char *accepted[2]={"C:/a.cfg","\\\\server\\share\\a.cfg"};
 for(unsigned i=0;i<2;i++){
  widen(accepted[i]);published[0]=0;
  assert(aot_settings_store(wide,240)==AOT_SETTINGS_OK && !strcmp(published,"version=1\nfps=240\n"));
  assert(is_temp(created,wide) && is_temp(moved_from,wide) && same(moved_to,wide) && !temp_owned);
 }
 /* 999 characters is the longest path and its temporary still fits. 1000, or
  * a buffer with no terminator, is refused without reading past it. */
 wide[0]='C';wide[1]=':';wide[2]='\\';for(unsigned i=3;i<999;i++)wide[i]='a';wide[999]=0;
 assert(aot_settings_store(wide,90)==AOT_SETTINGS_OK && is_temp(created,wide) && same(moved_to,wide));
 read_data="version=1\nfps=90\n";assert(aot_settings_load(wide,&fps)==AOT_SETTINGS_OK && fps==90 && same(opened,wide));
 wide[999]='a';wide[1000]=0;before=opens;
 assert(aot_settings_store(wide,90)==AOT_SETTINGS_INVALID && aot_settings_load(wide,&fps)==AOT_SETTINGS_INVALID);
 for(unsigned i=0;i<1000;i++)unterminated[i]=i<3?wide[i]:'a';
 assert(aot_settings_store(unterminated,90)==AOT_SETTINGS_INVALID && aot_settings_load(unterminated,&fps)==AOT_SETTINGS_INVALID);
 assert(opens==before);
 /* Persistence is only for an Apply in progress; an unknown saved value opens as 60. */
 AotFpsState idle;aot_fps_open(&idle,61);assert(idle.committed==60 && idle.pending==60 && !idle.applying);
 aot_fps_open(&idle,144);assert(aot_fps_apply_persist(&idle,1,path)==AOT_SETTINGS_INVALID && idle.committed==144 && opens==before);
 assert(aot_fps_apply_persist(0,1,path)==AOT_SETTINGS_INVALID);
 return 0;
}
