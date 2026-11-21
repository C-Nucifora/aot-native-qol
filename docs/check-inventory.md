# Portable checks included

Six original, existing synthetic host checks are included, extended only with
regression cases for review fixes, and without game fixtures or absolute paths:

- repeat-check.c: press/release/repeat timing at multiple rates and stock30 bypass.
- camera-check.c: wall-time angular equivalence and unknown/relative input bypass.
- ui-clock-check.c: duration, pause/time scale and no double correction.
- settings-check.c: strict seven targets, mocked atomic IO failures, replacement
  of a crash-left temporary file and sidecar ownership cleanup. Filesystem calls
  are mocked; it writes no real settings.
- native-state-check.c: Apply/recovery state and failure restoration callbacks,
  built without AOT_FPS_SESSION, where finish_apply persists the setting.
- commit-check.c: process-lifetime copied transaction, matching outcome and
  persistence/rollback coordination with mocked session/storage callbacks, and
  a watchdog-stop Retry notice that never replaces a pending error or job.

One check was added in review, because the shipped build defines AOT_FPS_SESSION
and the original native-state check covers only the other variant:

- native-state-session-check.c: the shipped variant of native_fps_state.c, where
  finish_apply runs the original once, never persists and leaves applying set
  for the menu, while display recovery still records display_restored.

Run sh tools/check_portable.sh. It uses Clang with AddressSanitizer and UBSan,
fails on any sanitizer report, keeps assertions enabled, writes executables
only in build/checks, and neither reads game files nor accesses a game process.
The original six are not new tests added to fill a checklist, and none of these
checks is gameplay proof.

Excluded private integration checks require generated original-image guards,
full mapped-image fixtures, or developer-local paths: native menu/resource
bootstrap, original bridge, full21patch startup/rollback/coexistence, emitted
native relay/provider integration and watchdog/native mode observations. Their
source fixtures/reports are not bundled. Local guard generation is available in
tools with explicit supported-image inputs, but packaging a portable version of
those integration harnesses remains a gap. No copied original instruction fixture
is substituted. Existing glyph/BC3 and archive checks execute during local asset
generation as documented; malformed archive regression fixtures remain private.
