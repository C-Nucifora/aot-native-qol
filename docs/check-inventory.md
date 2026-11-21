# Portable checks included

Six original, existing synthetic host checks are included, extended in review
with regression cases for fixes and with cases for gates and error paths they
did not reach, and without game fixtures or absolute paths:

- repeat-check.c: press/release/repeat timing at multiple rates, stock30 bypass,
  foreign repeat counters, and a third input object left native.
- camera-check.c: wall-time angular equivalence, unknown/relative input bypass
  and the pacing-0 gate.
- ui-clock-check.c: duration, pause/time scale and its (0,16] range, and no
  double correction. Since review it also builds ui_clock_provider.c: only the
  three proven UI roots, on the clock owner thread and with permission, are
  read, each field from its own offset in a synthetic image.
- settings-check.c: strict seven targets, mocked atomic IO failures, replacement
  of a crash-left temporary file and sidecar ownership cleanup, load errors
  (missing file versus I/O failure), the absolute drive/UNC path rule and its
  999-character limit, and the exact open and sharing modes. Filesystem calls
  are mocked; it writes no real settings.
- native-state-check.c: Apply/recovery state and failure restoration callbacks,
  built without AOT_FPS_SESSION, where finish_apply persists the setting.
- commit-check.c: process-lifetime copied transaction, matching outcome and
  persistence/rollback coordination with mocked session/storage callbacks, and
  a watchdog-stop Retry notice that never replaces a pending error or job.
  Also rollback jobs, the two coordinator fail-stops (a rollback that is not
  confirmed, a retained target that cannot be requested) and the path rule.

The separate focus module's existing check is run as well:

- components/focus/host_checks.c: guards, cold loader-lock refusal, rel32 limits,
  module pin, publication, and cache/protection rollback through the module's
  patch.c copy, plus the uncertain-rollback stop. The script writes synthetic
  guard bytes and copies the module sources beside them in build/checks/focus,
  so a locally generated private_guards.h is never compiled into the check.

Checks were added in review for code the original checks did not reach:

- native-state-session-check.c: the shipped variant of native_fps_state.c, where
  finish_apply runs the original once, never persists and leaves applying set
  for the menu, while display recovery still records display_restored. The
  shipped build defines AOT_FPS_SESSION; native-state-check.c covers the other
  variant.
- patch-check.c: the core patch engine, src/patch.c. Every patch is validated
  before the first write; a protect or cache failure at any patch rolls back to
  identical bytes and page protection; image bounds, page crossing, overlap,
  the 192-patch limit, rel32 limits and the near-allocation window. Its stubs
  model page protection and fail if a byte changes while its page is not
  writable.
- owned-files-check.c: SHA-256 known answers (the FIPS 180-2 examples, one
  million 'a', and every length up to 200), exact read-only loading of owned
  files with no leaked handle or allocation on any refusal, and the
  supported-executable gate refusing a full-length file with other bytes. The
  accepting case needs the real executable and is not covered.
- runtime-check.c: the frozen runtime/runtime.c, compiled as it is (no runtime
  file is changed for the check), against a fake checkpoint backend: the target
  set and intervals, session selection versus the bounded experiment, the
  native 30 Hz hold, conflict versus held fatal, write failures and a clock
  that runs backwards.
- native-backend-check.c: the frozen runtime/native_backend.c, also compiled as
  it is, in a fake image whose guard bytes are synthetic (taken from the image
  itself). Preparation refuses any guard, flow, mode-call or cap difference;
  the emitted Wait hook, mode-call relays and timing thunk are checked byte by
  byte with their branch targets; a selection is confirmed by the owner's Wait;
  a watchdog stop restores stock and holds it until a new selection; the
  display gate, including a selection queued while it is held; stock
  confirmation by the menu poll; conflicts; a write failure that keeps the
  previous policy; and the fatal stop when owned timing bytes change. The
  native mode setters cannot run on the host, so mode changes, and which relay
  reaches which setter, are not covered.
- session-check.c: the shipped session glue, src/fps_session.c, over an
  unchanged copy of the backend. Like the focus check, the script writes
  synthetic guard values and copies the backend beside them in
  build/checks/session. Built without AOT_FPS_TIMING. It covers start refusals
  and arming, the full 64-bit tick in the launch line, owner events only at a
  genuine owner Wait, the saved target loaded and applied at the first one
  (missing or refused gives stock 60, run as separate variants), ticket
  outcome and queued mapping, commit polling from the Wait, the watchdog-stop
  Retry notice once per stop, the display gate and the fail-stops.
  src/fps_session.c gained a compiled-out AOT_FPS_SESSION_HOST_CHECK seam, like
  bridge.c and fps_stage.c, so its x86 fail-fast instruction does not tie the
  check to x86 hosts; it does not change the shipped object. The notice's
  route through a native mode setter is not covered.
- tools-check.py: Python unittest cases for the asset tooling, built from
  synthetic in-memory inputs: asset_format.validate for both variants, every
  header field and the record bounds; the C loader's header and size constants
  agreeing with it; build_resolution_assets.py placing the four label tiles
  and records without disturbing the original blocks; and the archive parser's
  bounds in glyph_helpers.py (chunk framing, stored totals, terminator, table
  extents, size limit). It reads and writes no file and replaces Pillow and
  NumPy with empty modules, which the checked functions never use.
- resolution-check.c: aot_resolution_prepare and aot_resolution_capability with
  a synthetic manifest: the stock table guard, the 13-entry tables, the rel32
  encoding for each origin kind, no published table or patch after any
  refusal, and the stock width/alternate-height mode matching.
  resolution_runtime.c needs the generated manifest and is not covered.

Run sh tools/check_portable.sh. It uses Clang with AddressSanitizer and UBSan,
and python3 with its standard library for tools-check.py. It fails on any
sanitizer report or failed case, keeps assertions enabled, writes only in
build/checks, and neither reads game files nor accesses a game process.
Before any check runs, a small canary built with the same flags must be
stopped by a UBSan report, an ASan report and a failed assert; otherwise the
script fails, because no check could fail either.
It ignores CC; set AOT_CHECK_CC to use a specific Clang binary.
Apart from the checks added in review, these are not new tests added to fill a
checklist, and none of them is gameplay proof.

Excluded private integration checks require generated original-image guards,
full mapped-image fixtures, or developer-local paths: native menu/resource
bootstrap, original bridge, full21patch startup/rollback/coexistence, emitted
native relay/provider integration and watchdog/native mode observations. Their
source fixtures/reports are not bundled. Local guard generation is available in
tools with explicit supported-image inputs, but packaging a portable version of
those integration harnesses remains a gap. No copied original instruction fixture
is substituted. Existing glyph/BC3 and archive checks execute during local asset
generation as documented. tools-check.py covers malformed archive framing with
synthetic data; regression fixtures made from real archives remain private.
