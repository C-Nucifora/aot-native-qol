#!/bin/sh
# Synthetic host checks only. No game inputs or filesystem installation.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/checks
# Clang only; a general CC (often gcc) is ignored. AOT_CHECK_CC may name a clang.
compiler=${AOT_CHECK_CC:-clang}
# Shared by every C check below, and proved first by the canary.
cflags='-std=c11 -O1 -g -Wall -Wextra -Werror -Wno-ignored-attributes -UNDEBUG -DAOT_API= -fsanitize=address,undefined -fno-sanitize-recover=undefined'
# A check proves something only if a UBSan or ASan report, or a failed assert,
# stops it. Show that once with these exact flags before running any check.
cat > build/checks/canary.c <<'CANARY'
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv){
 /* Each fault leaves the exit status 0 unless its detector stops the run. */
 volatile int big=2147483647,sum=0;char *volatile p=malloc(4);
 if(argc==2 && !strcmp(argv[1],"ub"))sum=big+argc;
 if(argc==2 && !strcmp(argv[1],"asan")){free(p);volatile char c=p[argc];(void)c;return 0;}
 if(argc==2 && !strcmp(argv[1],"assert"))assert(argc<0);
 (void)sum;free(p);return 0;
}
CANARY
"$compiler" $cflags build/checks/canary.c -o build/checks/canary
build/checks/canary
# The group's redirection also hides the shell's report of an aborted canary.
for fault in ub asan assert; do
 if { build/checks/canary "$fault"; } 2>/dev/null; then
  printf '%s\n' "FAIL: a $fault fault did not stop the canary; checks could not fail" >&2
  exit 1
 fi
done
for name in repeat camera ui-clock settings native-state native-state-session commit patch owned-files runtime native-backend resolution; do
 flags=
 case "$name" in
 repeat) units=src/repeat_adapter.c;;
 camera) units=src/camera_rate.c;;
 ui-clock) units='src/ui_clock.c src/ui_clock_provider.c';;
 settings) units='src/settings.c src/settings_io.c src/sidecar.c';;
 native-state) units='src/native_fps_state.c src/settings.c';;
 native-state-session) units='src/native_fps_state.c src/settings.c';flags=-DAOT_FPS_SESSION;;
 commit) units=src/fps_commit.c;;
 patch) units=src/patch.c;;
 owned-files) units=src/owned_files.c;;
 runtime) units=runtime/runtime.c;flags=-Iruntime;;
 native-backend) units='runtime/native_backend.c runtime/runtime.c src/patch.c';flags=-Iruntime;;
 resolution) units='src/resolution.c src/patch.c';;
 esac
 "$compiler" $cflags $flags -Iinclude "checks/$name-check.c" $units -lm -o "build/checks/$name"
 "build/checks/$name"
done
# The separate focus module's own check, with SYNTHETIC guard bytes. Its sources
# are copied beside that header, so a local private_guards.h is never included.
focus=build/checks/focus
mkdir -p "$focus"
cp components/focus/aot_mod.h components/focus/focus_asi.c components/focus/patch.c \
 components/focus/host_checks.c "$focus"
cat > "$focus/private_guards.h" <<'GUARDS'
/* SYNTHETIC arbitrary bytes for the host check; not game data. */
static const uint8_t focus_guard[]={0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1a,0x1b,0x1c,0x1d,0x1e};
static const uint8_t wndproc_guard[]={0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,0x29,0x2a,0x2b,0x2c,0x2d,0x2e,0x2f,0x30};
GUARDS
"$compiler" $cflags -fdeclspec -DFOCUS_HOST_CHECK \
 "$focus/host_checks.c" "$focus/focus_asi.c" "$focus/patch.c" -o "$focus/check"
"$focus/check"
# The session glue over an unchanged copy of the backend, under the name
# fps_session.c includes, beside SYNTHETIC guard values (not game data). Its
# freestanding memcpy is renamed so the host C library keeps its own.
session=build/checks/session
mkdir -p "$session"
cp runtime/native_backend.c "$session/fps_native_backend.c"
cat > "$session/fps_session_private_guards.h" <<'GUARDS'
/* SYNTHETIC guard values for the session host check; not game data. */
#include "native_backend.h"
static const uint8_t fps_flow_0[47]={0},fps_flow_1[148]={0},fps_flow_2[150]={0},
 fps_flow_3[128]={0},fps_flow_4[72]={0},fps_flow_5[68]={0};
static const FpsPrivateGuards fps_private_guards={.timing={0},.clock={0},.timestamp={0},
 .wait_call={0},.simulation_cap={0xcd,0xcc,0x4c,0x3d},
 .flow={{0xddf24,47,fps_flow_0},{0x439c40,148,fps_flow_1},{0x439de0,150,fps_flow_2},
  {0x442600,128,fps_flow_3},{0xde6a0,72,fps_flow_4},{0xde760,68,fps_flow_5}},
 .mode_calls={{0xdcd3a,{0xe8,0x21,0x1a,0x00,0x00}},{0xdcd48,{0xe8,0x53,0x19,0x00,0x00}},
  {0xdd0e8,{0xe8,0xb3,0x15,0x00,0x00}},{0xdd472,{0xe8,0x29,0x12,0x00,0x00}},
  {0xde837,{0xe9,0x24,0xff,0xff,0xff}},{0xde843,{0xe9,0x58,0xfe,0xff,0xff}},
  {0xde859,{0xe8,0x42,0xfe,0xff,0xff}},{0xde899,{0xe8,0xc2,0xfe,0xff,0xff}},
  {0x2db0d2,{0xe8,0xc9,0x35,0xe0,0xff}},{0x2db3fa,{0xe8,0xa1,0x32,0xe0,0xff}},
  {0x2de5e1,{0xe8,0xba,0x00,0xe0,0xff}},{0x2de679,{0xe8,0x22,0x00,0xe0,0xff}}}};
GUARDS
"$compiler" $cflags \
 -DAOT_FPS_SESSION_HOST_CHECK -Dmemcpy=fps_session_memcpy -I"$session" -Iruntime -Iinclude \
 checks/session-check.c src/fps_session.c src/fps_commit.c src/patch.c runtime/runtime.c -o "$session/check"
"$session/check"
"$session/check" missing
"$session/check" invalid
# The asset tooling, from synthetic in-memory inputs; standard library only.
python3 -I -B checks/tools-check.py
printf '%s\n' 'PASS fifteen portable host checks; no game data or process access'
