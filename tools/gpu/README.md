# Standalone GPU frames and experimental scene presentation

Installed main `650c3ace…` and native21c/version `01.000.033` add source-14 precise blur. [Main bridge-ON/OFF build/relink checks](../../../selected-precise-blur-main-v1-proof/result.json) and [native21c static checks](../../../native-selected-precise-blur-v21c/static-checks.json) verify artifacts. The [native21c PS5 capture](../../../gpu-precise-blur-native-pixels-v1/device-first/result.json) checked all 2,073,600 pixels and all RGBA channels, maximum error one byte, no exclusions, 36 GPU passes and zero CPU effect layers. Subsequent [main installation](../../../selected-precise-blur-v1-device/install.json) preserved preferences and advancing CPU fallback; [native installation](../../../selected-native-precise-blur-v21-device/install.json) verified all five package files. The user confirmed smooth Cat animation, a correct clock and responsive Home on this pair; see the linked importing evidence. Existing captures below belong to their stated older artifacts.

The standalone PS5 application owns an EGL pbuffer and OpenGL 3.3 context and accepts PS5-local loopback TCP on port 9052. The previous installed selected V2 producer was `selected_frame_server.cpp`, with main `5653eb72…` and unchanged native v20/version `01.000.032` (`377a8c04…`). [Previous main installation](../../../selected-canvas-font-v1-device/install.json) preserved preferences and verified the native EBOOT unchanged; the [earlier native installation](../../../selected-native-effect-alpha-v20-device/install.json) records all five package files. The [main bridge-ON/OFF audit](../../../selected-canvas-font-main-v1-proof/result.json) passed. Source13 adds provided web Canvas fonts on the main-side CPU 320×180 path. [Automated console checks](../../../selected-canvas-font-v1-device/canvas-font-tests.json) passed authored/Matrix modes4/5 with the helper closed and restored Cat/settings. The [Matrix Home check](../../../selected-canvas-font-v1-device/home-matrix-font-v1.json) confirmed readable moving characters and responsive Home. The [restored Cat GPU check](../../../selected-canvas-font-v1-device/cat-gpu-restore-v1.json) confirmed animation, correct clock and responsive Home on main5653, with advancing GPU counters. See [provided-font import limits](../../IMPORTING.md#provided-canvas-fonts-schema-13).

The following clock diagnostics and Settings pause/resume observations were made on the preceding main `505ef43b…` with native20.
The main-only QuickJS Date correction derives local offsets from initialized
standard local/UTC calendar members, avoiding PS5's unset `tm_gmtoff` extension.
[Console time diagnostics](../../../selected-clock-v1-device/clock-tests.json)
matched native local fields and epoch bracketing (offset `-60` minutes).
The [current Home retest](../../../selected-clock-v1-device/home-clock-retest-v1.json)
confirmed a matching Cat clock and working animation; the earlier native20 check
had already shown Cat/plants/text and a responsive Home, with the clock still
wrong then. This is a narrow visual observation, without general FPS or complete
wallpaper-fidelity acceptance. [Settings pause/resume](../../../selected-clock-v1-device/settings-pause-v1.json)
passed with20seconds of unchanged frame/request/response counters, followed by
same-source GPU resume. The user confirmed correct clock and responsive Home
after returning. Game-launch behavior is a separate check.

It renders main-prepared values using selected immutable original rasters via
`SelectedSceneRenderer`, without evaluating authored scripts in the helper.
Schema 11 resolves dynamic printable ASCII strings to existing
indexed glyph geometry in the main-side VM; the helper stays asset-only and
adds no font provider or GPU shader. Schema 12 adds an authoritative unmasked
opacity effect-alpha scalar, addressed by final effect index independently of
layer alpha, through the existing LSPS value layout.

The prepared scene transport can group consecutive particle sprites with the
same material state. A group sends common draw values once and keeps varying
values as binary64 in source order. The sender enables this format after the
helper acknowledges it on the current loopback connection. An older helper
receives legacy scene frames after reconnecting. SceneScript and particle
simulation continue to run in the sender.

The [native20 authored FHD proof](../../../gpu-effect-alpha-native-pixels-v1/device-first/result.json)
passed all 2,073,600 pixels at tolerance 2, maximum RGBA `[0,1,0,0]`, with zero
exclusions, 128 GPU effect passes and zero CPU effect fallback layers. Missing
binding, reversed filter order, wrong slot and moved-to-layer-alpha controls all
favored the full reference. Controller evidence joins native provenance outside
the byte comparator. Capture used the preceding `c05c89a0…` main and native20;
the `b898b23f…` schema-12 main installation followed. It does not establish Home visual/pacing
acceptance or source-project fidelity. The personal Cat callback is host-verified
in its unclicked state; cursorClick input delivery remains disconnected.
[Normal console loading checks](../../../selected-effect-alpha-v1-device/effect-alpha-tests-attempt2.json)
passed for the lightweight opacity fixture and real Cat in CPU mode 4 and
helper-closed mode 5, including same-source mode switches, future-version
rejection, owned-fixture cleanup and original Cat/settings restoration.
See the [explicit offline atlas workflow](../../IMPORTING.md#scene-text-and-explicit-font-atlases-schema-11).

The historical native19 text proof remains separate:
[Text capture adjudication](../../../gpu-text-native-pixels-v1/device-first/root-adjudication.json)
retains the [original controller failure](../../../gpu-text-native-pixels-v1/device-first/result.json):
only its post-capture log regex failed; the same frame passed unchanged strict
pixel checks without a capture retry. Capture used the earlier `7125b727…` main
and native19; the `c05c89a0…`/native19 text pair was installed later. It compared
2,070,722 pixels, excluded 2,878 within the 0.125-pixel edge band, and retained
all 119,677 protected overlap pixels; max RGBA error was `[1,1,1,0]` at tolerance 2,
with no hidden-RGB exclusions. Console checks passed for live text/Date assertions and the new partial Cat bundle in CPU mode4 and mode5 with the helper closed (CPU fallback). Publication counts advanced294/292 and293/294 respectively; original Cat/settings were restored. The later narrow Cat Home retest above is separate from this historical native19 proof.

[Earlier blur proof](#earlier-fixed-blur3-native-proof) is separate from the
historical diagnostic/fixed-scene producers below:

- The default `GpuRenderer` is an authored quadrant diagnostic: red on the right,
  green in the top half of the returned image, blue alternating from
  `active_us / 500000`, and opaque alpha.
- `LIVESHELL_GPU_SCENE_PROBE` selects `SceneFrameRenderer`. It loads an authored
  `.lsw` bundle through `Engine::loadSceneData`, evaluates scripts and prepares
  normalized scene data at the requested time, draws textured GPU quads and
  supported planar 2D puppet meshes, and
  returns readback through the same frame transport. The native bundle is
  `/app0/liveshell-gpu-scene.lsw`; host runs use `LIVESHELL_GPU_SCENE_FILE`.

SceneData retains the bundle's original stored raster dimensions and bytes,
without substituting the CPU path's 320x180 proxy. Its borrowed assets are
immutable and valid until a successful load, clear, or engine destruction; the
quad renderer uploads that same asset list once. SceneData exposes no Canvas
script globals. This supports the normalized 2D scene subset, not universal
Wallpaper Engine support or execution of proprietary wallpaper shaders.

`scene_quad_renderer.hpp` supports transformed textured quads, visibility,
color/alpha, and `source-over`, `copy`, `lighter`, `multiply`, `screen`,
`source-in`, `destination-in`, and `destination-out` compositing. Eligible scenes
use `direct-opaque` only with opaque clear, no mesh layers, and active
source-over/copy layers whose assets are opaque, layer alpha is at least 1 and
effect chains are empty. Faint source-over, additive, transparent or effected
layers use the canonical GPU shader compositor and its per-layer RGBA8 boundary.
Other supported scenes use intermediate layer and composite targets. Multiply and
screen use shader composition: the fixed-function direct multiply path diverged
in a mixed-effect oracle, while shader composition passed the unchanged pixel
checks. This can cost performance in those scenes.

Current source supports **ordered chains of up to 16 opacity, waterwaves, pulse,
spin, shake, fixed blurprecise3 and source-14 blurprecise effects per layer**, with prepared animated source, mask, phase and
flow selection. Waterwaves includes mask red, phase-map red and UV scale, dual waves,
perspective depth gating, signed exponents and first-wave perpendicular motion.
Every pass writes source-sized RGBA8 before geometry, tint and composition.
Preflight rejects unrecognized named effects, malformed mesh geometry,
unsupported blend modes, invalid values, and resource bounds. It does not
implement arbitrary Wallpaper Engine effects/shaders or missing import
features. A partial import or fixture proves only the represented scene subset.

`scene_blur3_pass.hpp` implements only unit-scale, unmasked 3×3 blur. Each axis
uses integer `[1,2,1]/4` with clamp-to-edge and half-up RGBA8 output, including
alpha and hidden RGB. One normalized effect consumes two GPU passes and the
shared source-sized ping-pong targets. Mixed chains selected for CPU fallback
run entirely on CPU with the same per-axis quantization. No 7×7/13×13, mask,
alpha-preservation branch or general Wallpaper Engine shader is implied.
`scene_precise_blur_pass.hpp` adds the separate source-14 `blurprecise` operation:
static unmasked `BLURALPHA=1`, kernels 3/7/13, and per-axis scales 0.01–2.
It performs ordered horizontal then vertical source-sized straight RGBA8
passes, with linear/clamp filtering, half-up quantization after each axis,
and a 134,217,728 sampled-tap work cap. Precision-sensitive mixed chains
retain whole-chain CPU fallback; CPU filters its actual proxy texels, while GPU
uses the stored original raster dimensions. The older `blurprecise3` path is unchanged.

The converter recognizes only the pinned built-in precise-blur graph and
static supported controls; accepted imports emit an assumptions warning.
FBO `rgba_backbuffer` mapping/size, sampler, implicit routing and geometry
defaults in the original engine remain unknown. This explicit reconstruction
is not Wallpaper Engine parity or arbitrary shader support. See
[precise-blur import limits](../../IMPORTING.md#known-source-precise-blur-schema-14).
Native21c has its own authored PS5 pixel proof linked above; historical native18
blur pixels and host source-shader comparisons retain their original attribution.

Planar 2D puppet layers use the prepared posed geometry, including skeletal
animation, while retaining layer order among ordinary quads. Any scene containing
a puppet requires an opaque clear and **all active layers** to use `source-over`
or `lighter`; even an otherwise eligible opaque `copy` layer is rejected in that
scene. Other quad-only blend support remains available. Consecutive triangles
with disjoint interiors share a batch; overlapping triangles start a later
batch, preserving repeated primitives and their composition order. SAT checks
use uploaded float coordinates. This is bounded geometry processing, not a
universal numerical equivalence proof across rasterizers.

`scene_vertex_stream.hpp` filters triangles using the canonical CPU condition
`abs(area) <= 1e-12`, calculated from original coordinates in long double.
Nondegenerate original triangles that collapse to zero area after float
conversion are explicitly rejected. `scene_mesh_batches.hpp` caps a frame at
512 batches, 200,000 SAT pair tests and 2,000,000 grid-node visits. Geometry,
allocation and work-limit failures occur before target rendering. Prepared
geometry and retained source pixels remain immutable.

The installed puppet path samples the original source directly and reads the
previous RGBA8 backdrop in the mesh shader. Each disjoint batch prefills the next
RGBA8 backdrop by blit, then composes its triangles in order. The mesh shader
now clamps and rounds its final RGBA to the byte grid before export
(`floor(clamp(pixel,0,1)*255+0.5)/255`). This explicit color quantization
passed the authored native oracle; the actual hardware export format remains
unproven. A fresh mesh scene
allocates no floating-point sampled-layer target or MRT coverage target. Ordinary
quad scenes retain their RGBA16F intermediate path. Resize allocation failures
invalidate the success cache key. The CPU vertex-stream maximum remains
6,303,744 bytes, with an equally sized GPU vertex buffer; grid/stamp storage adds
655,360 bytes. Composition targets, retained assets/effects, transport buffers
and driver overhead add separate storage; individual bounds do not guarantee a
128 MiB total. The earlier RGBA32F/MRT prototype remains historical evidence below.

`scene_opacity_pass.hpp` performs opacity in a source-size RGBA8 target before
quad sampling/compositing. It accepts immutable level-zero RGBA8 source/mask
textures with identity RGBA swizzles, preserves source RGB without resampling,
and samples mask red with bilinear interpolation and clamped edges. It computes
`clamp((sourceAlpha * effect.alpha) * maskRed, 0, 1)` (maskRed is 1 when unmasked),
so effect alpha is applied before the final clamp. The helper owns its program,
VAO, sampler, output texture and FBO explicitly; it owns neither the context nor
input textures and has no CPU pixel cache. Cleanup requires the live context;
after context destruction only `abandon_context` is appropriate. Its borrowed
output is valid until the next render, cleanup, or context loss.

The opacity pass also accepts caller-owned destinations. `scene_effect_chain.hpp`
owns two shared source-sized targets for repeated/mixed passes (up to 32 MiB of
GPU pixel storage, separate from the 32 MiB retained asset budget).
`scene_waterwaves_pass.hpp` is independently authored GLSL. Planar base phases
use 32-bit unsigned turns. The renderer prepares the phase at the first texel
center and the step along each image axis, and the GPU wraps the phase before
converting it to float. The precision check accounts for phase quantization,
map sampling and the final texel offset. Unsafe clocks, discontinuous exponents,
large projected phases and horizons can still use the canonical CPU effect.
That fallback evaluates the entire layer chain from
immutable source pixels, preserving each RGBA8 intermediate, then uploads the
result for GPU composition. Its two CPU scratch images can each contain up to
16 MiB. Exact-sized scratch allocations bound requested pixel storage to 32 MiB,
including growth transitions. This preserves the accepted normalized parameter domain at a possible
performance cost; it is not a universal float error proof or arbitrary native
Wallpaper Engine shader compatibility. Timing logs expose `gpu_effect_passes`
and `cpu_effect_layers`. Scenes with waterwaves, pulse, spin or shake use manual four-texel quad
sampling to avoid hardware interpolation errors amplified by low-alpha blends;
other effect textures use that sampling too.

Pulse computes its phase, smooth/power scalar and channel gains in CPU double,
then applies gains on the GPU while retaining alpha. Huge positive gains on
inexact texel-center grids use the canonical fallback, preserving even its
small interpolation artifacts. Spin uses authored layer aspect, reduced CPU
trigonometry, elliptic/radial masking and per-neighbor repeat sampling. Shake
supports all 48 noise/direction/map combinations, independent animated flow,
phase and mask selection, shared flow/phase UVs and displaced red-mask mixing of
all RGBA channels. Nonlinear branch boundaries, narrow bounds and other
precision-sensitive cases use the whole-chain CPU fallback before any GPU pass.
Cached red ranges come from the same immutable uploaded assets. Evaluated
effect copies omit already-resolved animation lists rather than cloning them
per frame. These are authored normalized operations, not arbitrary materials.

## Transport and presentation

`src/liveshell_frame_protocol.hpp` defines fixed 32-byte little-endian request
and response headers, followed on success by top-down straight-alpha RGBA8.
Requests accept exactly 320x180, 640x360, 1280x720, and 1920x1080. Header validation
bounds allocation to 8,294,400 bytes. One frame is in flight; the server reads a
request, renders, and finishes its response before the next request. Sequences
must increase within a connection, and active time must not decrease. Header
reads and response transfers have two-second deadlines. The native oracle
client has a three-second connect deadline and a fifteen-second deadline per
frame. The server spaces requested frame starts by at least 34 ms. Idle
connections time out; clients can reconnect with a fresh sequence.

Accepted frame sockets enable and verify standard `TCP_NODELAY`. A native
45-second control removed the earlier approximately 100 ms response/next-request
handoff waits: 67 receive waits above 80 ms became zero, with the control's
maximum at 15.910 ms. Native production rose from 24.234 to 28.430 frames/s;
cached UI publication measurements rose from 23.640 to 27.603/s. Renderer phase
timing stayed similar. The user confirmed much smoother motion and accepted
the remaining minor cadence variation.

The earlier TCP_NODELAY native control is version `01.000.017`, EBOOT SHA-256 `262117`,
with the existing UI diagnostic main `51aad0` and authored opacity fixture
`da5d61`. Evidence is in the sibling workspace
`../gpu-tcp-nodelay-v1-device/nodelay-control-v1-first/`. Its original harness
stopped on a misspelled marker assertion after collecting the complete runtime
trace; `verification-recovery.json` records the independent offline verification
while preserving the failed harness receipt. GPU resume/disconnect checks were
not reached in that run. CPU restoration and owned-helper close passed; host
reconnect, malformed-request and pixel checks also passed. This control did not
capture or reuse a new UI per-frame trace and does not measure physical scanout.

The context is created on the first valid request. Rendering and animation time
advance only with requests. The native server has a bounded **600-second**
lifetime; host runs require an explicit duration from 1 to 3600 seconds. Callers
explicitly clean up the owned renderer. The CPU wallpaper path remains 320x180.

The wallpaper UI now has an experimental opt-in bridge:
`LIVESHELL_GPU_FRAME_BRIDGE` (CMake default OFF) enables mode 5 with a fixed
1920x1080 source. `src/liveshell_gpu_frames.hpp` uses the asynchronous worker for
network/staging-buffer ownership. The UI copies a completed, generation-checked
snapshot into a pinned byte array and uploads it to the back of two Texture2D /
ImageAsset pairs before publication. This is GPU rendering followed by readback,
TCP transfer, and UI texture upload, rather than a shared GPU surface. Disabled
or hidden demand is cancelled, and disconnection reports `waiting-gpu`.

The earlier pacing candidate consumes completed snapshots on UI refreshes while
submitting new requests on a separate 34 ms cadence, carrying the deadline
forward instead of resetting it on each refresh. Main SHA-256 `90ee11` was
installed at that stage. It was first tested with native helper `892736` unchanged. A short Home window recorded
245 publication and 245 receive-counter increments before Home became hidden;
the requested continuous 45-second capture did not finish. The saved CPU scene
was reselected and the owned helper closed normally. That interrupted run does
not resolve the reported hitch. A subsequent uninterrupted capture passed with
1,079 publications in 45.422 seconds (23.755/s), matching the receive-counter
increase. Pause/resume/disconnect checks passed, but the user confirmed the
recurring hitch remains. Evidence is in the sibling workspace
`../gpu-present-pacing-v1-device/gpu-scene-pacing-v1/`.
The successful retry is beside it in `gpu-scene-pacing-v1-retry/`.

The earlier helper supported the no-effect GPU scene path. At a later historical
stage, opacity-capable native v4 (EBOOT SHA-256 `675b1d`) was built, locally
reviewed, installed and verified on PS5. The earlier measured hardware
results below belong to the earlier main `6e755a` / helper `892736` pair and do
not prove the opacity integration.
The helper's limited lifetime and game/helper coexistence remain experimental;
complete lifecycle and gameplay coexistence validation is still outstanding.

## Host checks

Run these from the repository root with EGL/OpenGL development headers and
libraries installed. Optional output-directory arguments must name a directory
that does not exist; otherwise scripts create a fresh evidence directory under
`work/`, except the mesh script, which uses the Linux user cache. The mesh script
always compiles and links in `${XDG_CACHE_HOME:-$HOME/.cache}/liveshell-host-checks`,
including when its proof output directory is in the Windows workspace.

- `bash tools/gpu/test_host.sh [new-output-directory]` builds the diagnostic
  server and native pixel-oracle client, then runs an independent Python raw-wire
  and every-pixel oracle across all four sizes. It checks fragmented headers,
  reconnect after idle time, duplicate sequence rejection, malformed dimensions
  and reserved fields, and owned-process cleanup. Logs and `result.json` are kept.
- `bash tools/gpu/test_target_host.sh [new-output-directory]` checks borrowing the
  owned EGL/GL render target, custom draws, RGBA8 orientation/readback at all four
  sizes, GL state reset, failure teardown, and idempotent cleanup.
- `bash tools/gpu/test_worker_host.sh [new-output-directory]` connects the actual
  asynchronous worker to the diagnostic producer and checks frame contents,
  leases, cancellation/generations, idle demand, UI-call allocation/time bounds,
  and bounded stop.
- `bash tools/gpu/test_scene_opacity_host.sh [new-output-directory]` checks the
  standalone opacity helper on real Mesa, including masked/unmasked output,
  exact RGB, alpha within one byte value, source/mask layout rejection, immutable
  input parameters, feedback rejection, explicit cleanup, and reuse.
- `bash tools/gpu/test_scene_quad_host.sh [new-output-directory]` compares real
  Mesa quad rendering with CPU pixel oracles, covering transforms, compositing,
  direct-opaque rendering, retained source pixels, unsupported-scene rejection,
  resource bounds, and cleanup. It also covers integrated opacity. Rotated-edge
  exclusions are bounded; opacity cases additionally exclude RGB channels only
  where both reference and GPU alpha are zero. Alpha remains checked everywhere
  outside the bounded edge exclusions.
- `bash tools/gpu/test_scene_mesh_host.sh [new-output-directory]` builds and runs
  `scene_vertex_stream_test`, `scene_mesh_batches_test`, and the actual EGL
  `scene_mesh_gpu_test` with strict warnings and sanitizers. It checks overlapping
  and shared-edge triangles, both windings, repeated indices, clipping/UV bounds,
  posed clips, mixed quad/puppet order, opacity/pulse, preflight preservation,
  hostile GL state, immutable inputs, cleanup, and same-extent switching
  between ordinary RGBA16F and direct-source mesh paths. Every RGBA channel has tolerance 2, without transparent
  RGB exceptions. Edge exclusions are at most 0.125 output pixels from triangle
  or outer quad segments, capped at 5% per frame, and cannot mask mesh overlap
  interiors. Exact shared-edge cases exclude no pixels. Source/binary hashes,
  compile commands, per-test results and post-build/post-run source verification
  are retained.
- `bash tools/gpu/test_scene_waterwaves_host.sh [new-output-directory]` exercises
  the authored shader directly, including all 16 flag combinations, zero and
  negative depth, exponent-zero identity, input layouts/feedback and cleanup.
- `bash tools/gpu/test_scene_effect_chain_host.sh [new-output-directory]` compares
  ordered/repeated effects and all eight blends against CPU output, checks actual
  GPU and CPU-fallback execution, animation boundaries, extreme legal parameters,
  hostile inherited GL state, preflight preservation and cleanup.
- `bash tools/gpu/test_scene_pulse_host.sh [new-output-directory]`,
  `test_scene_spin_host.sh`, and `test_scene_shake_host.sh` check each authored
  pass directly against CPU RGBA, plus layout/state/lifetime failures.
- `bash tools/gpu/test_scene_named_effects_host.sh [new-output-directory]` covers
  all five operations, 48 shake combinations, mixed chains through 16 stages,
  all blends, animated maps and source selection, precision fallback and
  manually corrupted prepared scenes. It checks actual execution counters.
- `bash tools/gpu/test_scene_frame_host.sh /absolute/authored-scene.lsw [new-output-directory]`
  checks the authored scene-data/script -> GPU -> readback path both directly and
  through the loopback worker. It expects the authored four-layer/three-asset
  fixture, verifies original FHD/detail assets and scripted motion, and compares
  pixels within tolerance with bounded edge exclusions. It also tests missing
  bundles/environment, a generated unsupported spin-effect fixture, and cleanup.
- `bash tools/test_realtime.sh` runs protocol and threaded transport unit tests
  without creating a GPU context.

`CXX`, `PYTHON` (where used), `EGL_GL_INCLUDE_DIR`, and `EGL_GL_LIBS` override the
compiler, Python executable, include root, and whitespace-separated linker
flags. The scene-frame script also accepts `CC` and optional matching freshly
built `CONTENT_OBJECT_DIR`. For runtime libraries without development symlinks,
use `EGL_GL_LIBS='-l:libEGL.so.1 -l:libGL.so.1'`. The target and scene scripts
default to surfaceless software Mesa; ordinary EGL environment variables can
override this. Host results establish neither console frame rate nor native
cleanup behavior.

`SANITIZE=1 bash tools/gpu/test_host.sh` enables ASan/UBSan; the other GPU scripts
enable sanitizers by default (`SANITIZE=0` disables them). Mesa may retain driver
caches after `eglTerminate()`, so these GPU checks normally disable server/GPU
LeakSanitizer while keeping other sanitizer checks. For the diagnostic/worker
server, `FRAME_SERVER_ASAN_OPTIONS=detect_leaks=1` requests strict server leak
checks. Driver-cache retention must be distinguished from explicit GL/EGL
resource cleanup.

## Earlier fixed blur3 native proof

The preceding blur release main SHA-256 was
`7125b727b48aa3ab46e9f823163e66ce276be21f1429e3a6a3fd255ebd030741`.
Its native v18/version `01.000.030` EBOOT was
`5ec03f417ab2e9793e1dc03bc844d5d4be3dd40d86061a083325dcf02db3a042`;
release pins are in `work/releases/selected-blur3-v1`.

The [actual authored PS5 offscreen blur capture](../../../gpu-blur3-native-pixels-v1/device-first/result.json)
passed with 16 GPU passes and zero CPU effect layers. It checked 2,073,022 pixels
at full RGBA tolerance 2, maximum `[2,1,1,0]`; 578 pixels were excluded only in
the existing .125-pixel edge band. All 71,289 protected overlap-interior pixels
remained checked, with no hidden-RGB exceptions. All five discriminator checks,
including blur-disabled, favored the full scene. Captured RGBA SHA-256 is
`09c2b0c7ed0b013cbfa6e259e8de164b7300ab56bf32a85507548adea90fb8d7`.
This capture used the preceding web-font main `ecc9b812…`; it establishes native
v18's offscreen pixels, not later main-side UI presentation. Original Cat bundle
and snapshot bytes, preferences and helper state were restored after the trial.

The [earlier blur-main checks](../../../selected-blur3-v1-device/blur3-tests.json)
then advanced 294 authored version-10 CPU-mode-4 frames and 292 helper-closed
mode-5 CPU-fallback frames, preserved source identity across the mode switch,
and rejected version 11 without changing selection. The owned fixture was
removed and Cat/CPU-mode-4 preferences restored. CPU mode uses 320×180 proxies;
native rendering uses original rasters at 1080p, so backend quality can differ.
Sustained GPU Home presentation, user visual confirmation and pacing remain
pending. These results do not enable automatic WE blur import or general shaders.

## Historical v12 puppet native pixel proof and prior Home acceptance

Native v12, version `01.000.023`, was installed for this earlier proof with EBOOT SHA-256
`fc85922af7ae193caf89d653d6b4ffdba2cbcff8607c422e7953aadf28c1ba34`;
main was CPU-budget update `ae8d54` for that proof. The
[install receipt](../../../gpu-mesh-v3-device/install.json) pins five package files.
The one-line pre-export byte quantization uses renderer SHA-256
`3190c6aaf7f2c80910b069514d4a62a27fd48913c6a8508ffe039d7e69a16952`.

The [actual authored native pixel verification](../../../gpu-mesh-native-pixels-v2/device-v12-first/verification.json)
passed at scene time 1440 seconds: 2,073,022 checked pixels, RGBA tolerance 2,
maximum error `[2,1,1,0]`, zero channels above tolerance and no hidden-RGB
exclusions. It excludes 578 bounded edge pixels (0.027874%) within the unchanged
0.125-pixel band; all 71,289 true overlap-interior pixels remain protected and
none is excluded. All eligible channels favor the full scene over four removed
baselines: mesh-disabled 818,984; overlap-removed 180,189; layer-order 135,184;
bind-pose 621,421.

The raw 8,294,400-byte native frame has SHA-256
`d13cdff367dad5618f3f232ea84f2dba31da0490a9ee53af2d9df9e84d2866cb`
and FNV `ce8e7a4dda6f994a`. The verification joins actual capture/session/install,
comparator, helper and 202-entry frozen-stage identities outside the comparator;
its own `native_provenance_verified=0` print remains an accurate statement of
its pixel-only process scope. The
[complete session](../../../gpu-mesh-native-pixels-v2/session-v12-first.json) and
[restore receipt](../../../gpu-mesh-native-pixels-v2/fixture-install.json) confirm
exact default Cat restoration, all five pins, CPU mode 4/preferences preserved,
normal helper close and no pending restore. This establishes the quantization
mitigation for this native fixture, not the actual hardware format or universal
float equivalence.

The sustained Home/lifecycle and physical feedback belong to **prior native v11**,
EBOOT `4688d0`, in
[its capture](../../../gpu-mesh-v2-device/mesh-v11-first/result.json): 1,131
publications in 45.365 seconds (24.931/s), 1,155 native records, hidden/disabled
freeze, resume, disconnect waiting and normal cleanup. The user said,
“Keeps animating smoothly; Home responsive”. Forty-seven sampled CPU timing lines
had median draw-call 3.058 ms/readback 29.074 ms; the first active time was
226,000 microseconds after confirmed UI clock reset. **No new sustained v12
Home capture is claimed.** V12 keeps that pipeline with the one-line color fix;
the prior feedback is separately attributed.

Host evidence for the same `3190c6` header includes the
[real Cat/Lucy v6 checks](../../../gpu-real-puppet-host-v6/result.json) and the
[byte-quantization copy experiment](../../../mesh-byte-quant-host-experiment-v1/postchecks.json).
Earlier [65-frame direct-source checks](../../../mesh-direct-source-v1-proof/host.log),
[corrected-mask authored checks](../../../gpu-puppet-fixture-host-v2/result.json),
[7,200 model-preflight cases](../../../gpu-puppet-preflight-soak-v1/result.json) and
[quad/named regressions](../../../mesh-existing-regressions-v4/result.json) retain
their original source attribution. The authored mask correction retained the
band/tolerance and protected true overlap interiors; its earlier failure remains
preserved.

This remains one fixed partial Cat scene in opt-in mode 5, an application slot
and a 600-second helper. Planar puppets require opaque clear and active
`source-over`/`lighter`; CPU mode 4 remains available. Full WE, shader and web
support, gameplay coexistence and universal numeric coverage remain unfinished.
The broader goal remains active.

### Historical v11 strict native comparison failure

The [v11 comparison](../../../gpu-mesh-native-pixels-v1/session-v11-first.json)
failed: 68 channels/pixels above tolerance 2, maximum RGBA `[4,3,3,0]`.
Its capture succeeded and default Cat was restored. That unchanged evidence is
separate from the v12 PASS; no failed receipt or old proof was rewritten.

## Historical RGBA32F puppet prototype

The earlier prototype strict mesh proof is in the sibling workspace
`../mesh-gpu-final-v2-proof/`: all three tests passed, with 65 frame checks,
2,124,135 checked pixels, 7,065 bounded edge exclusions and 44,542 checked
overlap-interior pixels. Same-extent storage switching and cleanup passed.
`../gpu-real-puppet-host-v4/result.json` records 12 passing Cat and Lucy frames
at 320x180 and 1920x1080, strict RGBA tolerance 2 and observed maximum error one
byte. Those comparisons use the same evaluated scene for CPU and GPU, bounded
0.125-pixel edge exclusions, protected overlap interiors and no hidden-RGB
exceptions. The imported fixtures remain partial; these are host results.

Native v10, version `01.000.021`, was installed with EBOOT SHA-256
`d78c2b6684e00a71174342910b503f248ddc3b1b1e40640e5f91f751c14170ac`.
The main at that trial was CPU-budget update `ae8d54`
(`ae8d544bf88edf4db9d9c123d45dac9786320aba348c862405f567f8787da408`,
bridge ON, pacing trace OFF). Installation verified exact readback of five
files in `../gpu-mesh-v1-device/install.json`. **The first native puppet trial
failed; this build has not passed Home/lifecycle/visual acceptance.** The user
saw two or three eye changes followed by a frozen image. The native log recorded
only five frames, approximately 1.59 seconds per draw-call phase, then
`Scene mesh triangle collapses at float precision`. The controller had not
established the intended scene-clock reset before capture; that limits its
clock-specific conclusions. CPU mode 4 was restored and the owned helper closed.
Evidence is `../gpu-mesh-v1-device/mesh-v10-first/native-before-cleanup.log`.
Installation readback and host pixel tests do not establish PS5 puppet runtime
success. The first active timestamp was about 2,152 seconds. The direct-source v11 path
above supersedes this failed 32F/MRT prototype; no native pixel parity is inferred
from that presentation improvement.
See [script CPU timer evidence](../../REALTIME.md#installed-script-cpu-timer-evidence).

This remains a fixed bundled `CatAndBeePuppetPartial.lsw` experiment in opt-in
mode 5. The native helper occupies an application slot and has a 600-second
lifetime. CPU mode 4 remains available. Random script state in the imported Cat
fixture also prevents treating independently evaluated CPU/native frames as an
exact cross-instance pixel oracle. Full import/shader compatibility, gameplay
coexistence, physical scanout and uniform pacing are not established.

## Historical native named-effect proof

Native v8, version `01.000.019` (EBOOT SHA-256 `8ab9e7`), was installed with
exact readback; main `51aad0` was unchanged at that stage. The fixed authored fixture published
1,250 images in 45.35 seconds (27.563 publications/s). Hidden/disabled request
pause, enable/resume, peer disconnect, normal helper close and restoration of
`CatAndBeePuppetPartial.lsw` in CPU mode 4 passed. Sampled native timing lines
reported zero CPU fallback layers. Runtime evidence is
`../gpu-named-effects-v1-device/named-effects-v8-first/result.json`; installation
readback is `../gpu-named-effects-v1-device/install.json`.

At scene time 1440 seconds, native 1920x1080 RGBA matched the full CPU oracle
on 2,073,014 pixels with maximum error `[2,1,2,0]` and tolerance 2. One immutable
0.125-pixel edge mask excluded 586 bounded edge pixels; there were no transparent
RGB exclusions. Removing each operation from the CPU baseline gave positive
discriminator counts: opacity 61,892; waterwaves 23,497; spin 100,983; pulse
101,151; shake 16,591. Every discriminator favored the full chain; none favored
the removed-operation baseline or neither. The hashed capture and comparator
receipt is `../gpu-all-named-native-pixels-v1/device-v8-first/verification.json`.

That historical build used an experimental fixed bundled scene in opt-in mode
5, with a 600-second helper lifetime and no GPU puppet support. The CPU wallpaper
path remained available. The capture proves that normalized fixture at one time;
it does not establish arbitrary shader compatibility, gameplay coexistence,
physical scanout, uniform pacing or a native performance claim from pixel tests.
Earlier proof sections below retain their original evidence and limitations.

## Host effect-chain evidence and historical native proof

`work/scene-waterwaves-gpu-host.wrC6ZD/host.log` records 64 direct-shader
frames and 63,232 checked channels: maximum error one byte, five differing
channels, none above one. This includes all 16 shader branches and explicit
zero/negative projective-depth and exponent-zero cases, without a CPU fallback.
Three isolated mutations (phase sign, second-wave displacement direction and
mask alpha instead of red) each failed the pixel oracle; their source hashes
and captured failures are in `work/waterwaves-shader-mutations-20261117-024509/`.

`work/effect-chain-host-final-v1/host.log` records 148 integrated frames,
9,963,876 checked pixels and 38,725,821 compared channels, maximum error two
bytes. It excludes 924 bounded rotated-edge pixels and 1,129,683 RGB channels
where both outputs have zero alpha; alpha remains checked outside edge bounds.
Explicit counters verify shader execution for all 16 ordinary combinations and
CPU fallback for precision-sensitive cases. The unchanged quad/opacity oracle
also passed in `work/effect-chain-regression-final-v1/`. These are host Mesa
results; the following native evidence is scoped to the authored fixture.

Native version `01.000.018` (EBOOT SHA-256 `2b9ae4`) was subsequently installed
with exact five-file readback. The authored waterwaves fixture passed a
45.283-second Home capture with 1,251 publications (27.626/s), hidden-no-requests,
disabled-no-requests, enable/resume, peer disconnect and saved Cat and Bee scene
restoration. Its complete native trace contains 1,277 successful frame records;
sampled timing lines report seven or nine GPU passes and zero CPU fallback
layers, as visibility changes. The user saw two shapes warp while Home remained
responsive, but did not see the violet circle distort. A subsequent native
frame capture at scene time 1440 seconds resolved the renderer question: all
2,073,014 checked pixels matched the canonical warped scene within RGBA error
`[2,2,1,0]`, excluding 586 bounded edge pixels and no transparent RGB channels.
Disabling only the violet layer's water operation produced 10,984 mismatching
pixels; all 19,624 discriminating channels favored the warped result. The
circle's authored deformation is subtle (about 2.29 display pixels RMS at that
time). The user's visual observation remains recorded separately. Pixel proof
is `../gpu-waterwaves-native-pixels-v1/device-idle-v2/verification.json`.
Runtime capture evidence is in the sibling workspace
`../gpu-effect-chain-v1-device/waterwaves-v7-first/result.json`; installation
readback is in `../gpu-effect-chain-v1-device/install.json`. This is neither
native coverage of all numeric cases nor arbitrary Wallpaper Engine shaders.

## Host opacity evidence and historical native proof

`work/scene-opacity-gpu-host.dpRouB/host.log` records the standalone helper PASS:
23 frames and 16,818,584 checked channels, with exact RGB and alpha tolerance of
one byte value. `work/opacity-integration-quad-final-20261117/host.log` records the
integrated quad PASS: 157 frames, 16,068,783 checked pixels, 1,617 excluded edge
pixels, and 841,752 excluded fully transparent RGB channels in opacity cases
only. Alpha is still checked outside the edge exclusions. These exclusions
limit the pixel comparison and are not proof of exact transparent RGB parity.
The original full pipeline passed again in
`work/opacity-integration-pipeline-20261117/`. The new authored opacity bundle
also passed the complete scene-data/script/GPU/readback path directly and
through the loopback worker in `../gpu-opacity-fixture-v1/gpu-host/`: each mode
checked 6,449,345 pixels with strict RGBA tolerance 2 and 1,855 bounded edge
exclusions, without transparent-RGB exceptions. Animated mask selection and
explicit cleanup passed. These are host Mesa results.

Native opacity subsequently passed a 45-second Home capture at 23.141
publications/s, disabled-no-requests, enable/resume, peer-disconnect handling,
and saved-scene restoration. The user confirmed moving transparency bands and
responsive Home. Evidence is in
`../gpu-present-pacing-v1-device/gpu-opacity-v4-first/result.json`; install
readback is in `../gpu-present-pacing-v1-device/native-opacity-v4-install.json`.
This verifies the authored opacity subset, not arbitrary Wallpaper Engine
effects or resolution of the separately reported recurring hitch.

## Historical device evidence and limits

The sibling workspace capture
`../scene-data-v10-device/gpu-scene-v3-performance/result.json` records successful
native **1920x1080 scene presentation on Home** with the earlier native helper
SHA-256 `8927365e3c4b93de5b064ffd67c991e2fd6936b58cb24714fd509fc3cccfd1ef`.
It reports **1,048 UI publications in 45.313 seconds = 23.128 publications/s**,
standalone scene rendering, the opaque direct path, no new requests during the
disabled samples, resumption after enable, and `waiting-gpu` after normal helper
close. Its initial hidden-pause check was skipped. The user confirmed smoother
animation but still reported recurring roughly two-second choppiness; average
publication rate does not establish even frame pacing or resolve that report.

UI publication counters measure completed image assignment, not physical display
scanout, unique displayed frames, or end-to-end latency. The helper's
`evaluate_us`, `target_us`, `upload_us`, `draw_call_us`, and `readback_us` logs are
CPU wall-time intervals around those stages. In particular, draw-call submission
time is not a GPU execution timestamp; readback can include deferred GPU work.
Those timings exclude subsequent socket transfer, UI copy/upload, publication,
and scanout. At that stage, the uninstalled pacing candidate still needed
another device capture and visual check before claiming an improvement.

Earlier quadrant-only evidence remains useful for transport/readback, separately
from scene presentation. `work/gpu-app-device-20261116/frame-server-v5/home-gpu-proof.json`
records four 1080p frames with 8,294,400 pixel checks in 159 ms foreground and
139 ms at Home, with `Render.NPXS40002` focus before/after the Home run. The later
`work/home-visibility-v9-3-device/visibility-test/result.json` checked the scene
gate correction: pause when covered, resume at Home with the helper open, and
continued CPU animation after normal helper close. Its concurrent four-frame
1080p diagnostic took 166 ms. These short samples do not establish sustained
scene presentation, gameplay coexistence, or explicit native renderer cleanup.

The native nonblocking socket-option implementation is documented beside the
code in `src/liveshell_frame_io.hpp`. Sources are Sony's upstream WebKit
PlayStation `UniStdExtrasPlayStation.cpp` at commit
`fa48a642a510403b15396bea6a91eeef5099c54d`, and the PS5 option constant in
`darkxex/ProsperoStore` `src/net/curl_request.cpp` at commit
`077bba2074ba1c4fe14c614c287a71f76e40a03b`. The native check verifies disabled
and enabled states: its getter returned **256** when enabled, which means nonzero,
not an exact value of 1. No debugger, loader, or injection mechanism is introduced
by this loopback transport.
