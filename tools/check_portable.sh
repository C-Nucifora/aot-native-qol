#!/bin/sh
# Synthetic host checks only. No game inputs or filesystem installation.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/checks
# Clang only; a general CC (often gcc) is ignored. AOT_CHECK_CC may name a clang.
compiler=${AOT_CHECK_CC:-clang}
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
 "$compiler" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-ignored-attributes \
  -UNDEBUG -DAOT_API= -fsanitize=address,undefined -fno-sanitize-recover=undefined $flags -Iinclude \
  "checks/$name-check.c" $units -lm -o "build/checks/$name"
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
"$compiler" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-ignored-attributes \
 -UNDEBUG -DAOT_API= -fsanitize=address,undefined -fno-sanitize-recover=undefined -fdeclspec -DFOCUS_HOST_CHECK \
 "$focus/host_checks.c" "$focus/focus_asi.c" "$focus/patch.c" -o "$focus/check"
"$focus/check"
printf '%s\n' 'PASS thirteen portable host checks; no game data or process access'
