# Design: detached window-effect presentation

Stock Hyprland supports current-output continuations for eligible Burn
observations. They are source-free by default; an explicit original-wallpaper
opt-in permits only the separately authorized wallpaper source described in
[the shader package guide](shaders.md#original-and-reactive-wallpaper).
Placement alone does not authorize sampling window pixels or lower-scene
content. The earlier private patched-compositor detached-owner receipt and
fence ABI proposal is superseded, not a dependency or next step.

## Owned Close and sealed aftermath

With an owned Close, Hyprimate draws its retained snapshot while the native
`CWindowFadeout` weak reference expires immediately. Earlier observations
were never approved because `fadeout_facts` was null. The host now obtains
owned-close facts from `CWindowAnimations::continuation_close_facts`. Close
identity can be minted before its event producer exists: `close_producer()`
admits only the newest producer of the same handle and program generation,
avoiding a stale Open incarnation and allowing a blur-on close with no prior
producer.

`CHyprWindowPort::owner_privacy` reads the live `noScreenShare` rule at every
check. `track_owner_privacy` installs a stock window `updateRules` listener
that revokes immediately and a destroy listener that records the final rule
state. After destruction no rule can apply. No live window and no destroy
observation means unknown, which fails closed; protected state revokes and
interrupts a public close while preserving native fallback.

When an owned close record ends after validated unprotected retained proof,
the broker's `seal_observation` seals producer input: no later observations
from that producer are accepted. The worker has received only geometry, seed,
progress and parameter records, never window pixels, WASM memory or GPU
buffers. A sealed scope continues with host-only validation each frame:
session unlocked; same output epoch and incarnation, geometry, scale and
transform; same regular and special workspace; footprint contained in the
current output; same producer generation; and unprotected, known owner
privacy. The native fadeout render box and pre-blur box animate during owned
close and are not compared in long-lived proof; footprint containment bounds
geometry. Comparing those boxes recreated blur-on proof about eight times per
close.

The aggregate scope is shared per output and workspace, like native
`CBurnGround` areas, and settles only after other windows stop contributing.
If a sealed proof shares the scope, a mapped proof that fails because its
owner moved, resized or departed is released with `scoped proof released
reason=owner_changed|owner_departed` instead of retiring the scope, provided
that proof is not protected and has no host failure. Previously such a failure
retired the aggregate and present-time revalidation failed the entire output,
bumping its incarnation and erasing the earlier aftermath. Protection still
revokes producers and the shared aggregate through acceptance and close paths.

Rendering also requires the unchanged stock `live_route`: a normal output pass,
not a capture or snapshot re-render, with the session unlocked, no zoom and a
matching output. Stock capture guards revoke the affected continuation scope
and repair its previous footprint; capture and snapshot re-renders do not
borrow wallpaper or paint the continuation. A `render_begin not a live route`
denial for zoom or a locked session is not a reason to weaken the predicate.

Lock, output, workspace, geometry or producer changes, the 60-second cap,
and completion retire via existing cleanup debt and repair. A unit test checks
that retirement leaves repair debt and a repair submission settles it.

A sealed scope whose committed material has stopped running retires as
`complete` when broker `scope_settled` sees a committed scope with nothing in
flight and no retained work. Previously an idle sealed scope later failed the
stall guard, bumping the output incarnation. If work is pending but the last
drawing footprint is empty, the stock host adds one pixel of damage so
Hyprland runs the render pass and the continuation ticks; without damage there
is no pass and the tick stalls.

Private nested stock Hyprland 0.57 NVIDIA renderD129 package evidence
(`/tmp/bu-final4`) covers both blur modes: approval, owner destroyed, close
record end, sealed proof, draw and promoted results after sealing, retirement
for `complete`, terminal retirement and final background difference 0.0.
Seal-to-retirement was 2.26 s blur-off and 2.19 s blur-on. Timed output
captures after sealing differed from background by mean 1.75→0.90→0.25
blur-off and 1.66→0.78→0.21 blur-on, showing a visible fading aftermath.
In both modes the aftermath-lock phase sealed then retired for `lock`, with no
draw or promotion after lock and unlocked background difference 0.0; blur-on
harness correlation was fixed after this run. Protected blur-off recorded
`owner_protected` revocation, denial and protected Close fallback (admission
result 2); protected blur-on Close also fell back natively. Blur-off
cross-output recorded overlap denial; in both modes spanning Close rejected
the bind crop and fell back natively. Blur-on had no overlap receipt because
mapped blur Open/Move is unsupported. Output removal and recreation succeeded
and final background difference was 0.0.

In `/tmp/bu-final9`, the `aftermath-concurrent` phase opened a second window
after sealing and moved it six steps. Both blur modes kept the sealed
aftermath presenting, with 114 promoted results during activity and zero
disruptions. After the second window closed the shared scope retired for
`complete`, and the final capture matched the background (difference 0.0).
Plain close seal-to-retirement was approximately 2.0–2.4 s across runs.
The `tests/nested/burn_package_evidence.py` harness provides `--blur` and
`--mode` selectors and phases `close`, `aftermath-concurrent`,
`aftermath-lock`, `owner-revocation` and `cross-output`.

`window-animations-tests` covers sealing and privacy, shader-package and
continuation tests passed, and Burn replay passed on NVIDIA GLES 3.2 and Mesa
llvmpipe GLES 3.0. These do not establish perceptual similarity to native,
phase-matched native-relative performance, Construction mapped blur,
Burn/Construction blurred mapped Open/Move/Resize, or independent visual
confirmation of every frame beyond capture images.

## One ordinary package, separate ownership

A package may need an independent screen simulation after a window finishes its animation. The screen runtime should own a separate instance of the same prepared package generation, keyed by output incarnation and declared continuation. Do not move the window WASM store, borrowed source, private texture state, or fadeout identity into the screen runtime. Packages implement the simulation, materials, and within-layer ordering. The compositor owns scope, timing, clipping, damage, and retirement.

The drawable Bubble screen's film, microbubble and bead passes use their
generated geometry and the film lookup texture; they do not require a
post-wallpaper lease or sample window pixels. This is distinct from the
window membrane and curl materials, which can use the lower-scene input.
Thus the absence of a wallpaper lease does not by itself prevent the
screen wake from being drawn.

One shared output instance is necessary where several windows contribute to a single effect. Burn combines visible heat/damage fields by maximum before drawing; separately alpha-composited per-window fields do not produce the same image. Keep regular workspace, special workspace, and output-wide contributions distinguishable. Hidden Burn fields must age without displaying; pinned contributions are output-wide. Bubble deposits stay at the logical coordinates of the output that received them.

## Ingress and two publication points

A declared bounded record layout specifies finite typed values, maximum count and byte size, and ingress point. Copy the accepted payload once. The host, not the guest, stamps the output incarnation, generation, scope, producer identity, and revision. No texture names, compositor IDs, borrowed linear-memory addresses, or native pointers cross this boundary. Record notices carry physical progress, completion, interruption, and revocation as values, not as retained window references.

* **Accepted owner draw.** Bubble submits impacts, wakes, and film on the first accepted live revision. Stage them during Project. Publish only after the mapped transformer result or retained close composite is accepted and revalidated. A successful private GLES render alone is not enough. A repeated owner receipt, matte, or replay never enqueues a record. Accept records after the collecting traversal so drawing later in the same traversal cannot see a mixture of old and new screen state.
* **Approved pre-paint observation.** Burn can publish source-free stamps while its real window retains native presentation. Validate after the final post-apply checks, including retained close geometry and ownership where relevant. An explicitly permitted native-presentation result is not the same as fallback after denial. A declined or protected observation must not publish. The stock current-output route denies footprints crossing outputs.

The implemented [v2 producer receipt](wasm-effects.md#continuation-declarations)
correlates a staged batch with its eventual broker outcome. Acceptance is
enqueue after the applicable approval, not screen presentation. Rejection,
expiry or revocation can terminate pending work; later revocation of accepted
work invalidates continuation state without rewriting its acceptance receipt.
This bookkeeping does not itself authorize output.

For worker producers, the host can reserve bounded source capacity before
offering the original observation to the worker. It retains that
observation's frame, owner, progress and event seed and supplies a
revocable source token, distinct from the batch's publication correlation
ID. Approval must match the original live frame and host-owned identity;
the selected result is claimed once and each reserved declaration can be
adopted once. Reservations expire after two seconds and are canceled when
unused or invalidated. A result arriving in a later frame cannot be
reinterpreted as that frame's observation, and the first Close fadeout is
not eligible for this reservation. Missing reservation or approval denies
publication rather than granting it from the worker's readiness. The
[worker import contract](wasm-effects.md#continuation-declarations)
describes the token and receipt. This is bounded ingress groundwork, not
authorization to display a continuation or sample a compositor source.

Use separate screen revisions. An authoritative output tick consumes its bounded records once, advances the screen simulator, stages a damage footprint, and attempts presentation. Promote only after accepted presentation. If a mutating update fails without rollback, retire rather than present partially updated state. Any permitted replay renders an authorized committed revision only, without intake, clock advance, guest invocation, or resource swap. Deny capture by default when the scene identity or permitted destination is unknown. The `DestinationLive` workspace capture route is a capture, not authoritative output rendering.

## Placement does not grant sampling

| Placement | Actual native need |
| --- | --- |
| After wallpaper, before Bottom shell | Burn ground and its ordered debris. The compositor stage is `RENDER_POST_WALLPAPER`, not the later `RENDER_PRE_WINDOWS`. |
| Under a matching owner; otherwise after windows | Bubble wake. Native queues into the outer pass at `RENDER_PRE_WINDOW`. The callback runs before body/pop-up selection and before transformer redirection on the pinned Hyprland; it is not a nested-source or body-only receipt. Any stronger owner-local placement needs an explicit body-group check on the actual output. Ignore popup-only events. |
| After windows, before Top and Overlay | Bubble landed deposits precede the fallback wakes. Preserve the placement relative to retained tails and ordinary, special, and pinned window bodies. |

Use the existing `PluginRuntime` and `WindowAnimations` stage hooks with a physical output/context/target identity, checked again at deferred display. Direct scanout can bypass pre-render hooks; when a screen revision or final erase is pending, the existing precheck route must inhibit scanout. A changed output size, scale, transform, context, or generation invalidates pending and committed references.

An admission decision needs positive target identity, not just a logical
`MonitorId`: confirm the backing output incarnation, physical extent and
transform, current GLES context and pass target at deferred execution.
The native `preWindowRender` transformer hook is a precedent for checking
the nested body group, not for granting an effect desktop pixels or
moving the existing outer wake into a package-readable window source.

For the first normal post-windows route, the proof starts at the pinned
Hyprland's `RENDER_BEGIN` for an acquired normal output buffer. Collect at
`RENDER_POST_WINDOWS` into its primary pass and revalidate the same
submission, monitor/output/workspace incarnations, GLES context, scene
framebuffer and draw binding when the queued element executes. The
intermediate scene framebuffer is `mainFB`, not the distinct swapchain
`outFB`. A workspace `DestinationLive` capture is not a normal output
even when it borrows those scene resources. A missing or culled element
does not commit a revision. `RENDER_POST` precedes output commit and does
not prove presentation. Historical isolated first-copy and post-export mirror
experiments do not establish production exclusion or asynchronous submission.

The [private Hyprland 0.57.0 probe](/var/tmp/hyprimate-post-windows-target.0sTE4s/host-ordering-static-host/observations.json)
used the installed build at `0aa6745f705f`, not the repository's locked
0.57.2 build. It verified the normal scene path on an RTX 5070 Ti at
scale 1 with a normal output transform. Three pixels in the same
submission showed the synthetic rectangle above the ordinary client,
below an overlapping Top-layer
strip, and visible beyond the client. A deliberately wrong GL draw
binding declined the rectangle and preserved all three scene pixels.
The first requested export after the accepted one-shot draw contained
zero marker pixels. That export may have used a new full-damage render;
it does not qualify a retained continuation, a pending/same-submission
export, mirror reuse, or display presentation. The three-pixel synchronous
check ran only in the test plugin.

The opt-in [retained-footprint witness](/var/tmp/hyprimate-retained-output.rAVNgz/evidence/retained-footprint/retained-receipt.json)
proved preservation in the **acquired swapchain output**, not just
`mainFB`, on the private NVIDIA Wayland backend with installed Hyprland
0.57.0. Before paint, submission 17 reacquired the buffer from committed
seed submission 8. All 25 pixels in the 5×5 marker patch matched outside
the 8×8 current and final damage. The probe read the acquired output
without writing to it and confirmed the subsequent buffer-matched
commit. This is not a display presentation receipt.

The `--retained-erase` comparison then simulates a late disable after
that positive observation. The [private control and repair receipts](/var/tmp/hyprimate-retained-erase.qnkUEb/evidence/observations.json)
follow the observed buffer through scene-to-output copy and its matching
commit. Without repair, all 12,200 marker pixels survived the disjoint
8×8 damage. With pass-planned full damage, no marker remained and all
16,200 pixels in the original footprint matched the pre-seed baseline
within 2/255 per RGB channel. Scene-pass and final damage both covered
the footprint on the repaired submission. This is a synthetic disable,
not a protected-content revocation or an export/mirror receipt.

The [first native mirror comparison](/var/tmp/hyprimate-first-mirror.D6E3MQ/evidence/)
also passed on installed Hyprland 0.57.0 with two private NVIDIA Wayland
outputs. An authorized ext-image-copy-capture client captured the real
client glyph, destroyed each frame, and kept its session parked. A later
ordinary client repaint cleaned the source output while the identical
native mirror backing still contained the old glyph. After the next
source damage snapshot, the probe enabled the real destination mirror.
Sequential native frame calls correlated the source copy and the first
destination draw with their buffer-matched synchronous backend commits.
The control consumed the stale glyph; the repair consumed the clean
glyph. Both consumed all 64 changed pixels of a separate in-damage
sentinel, excluding an untouched or newly blank mirror source.

This proves a first **mirror** consumption after a prior authorized
capture, not first-ever export, protected-content revocation, an actual
continuation broker, asynchronous commits, or display presentation.
Normal first screencopy and initial mirror setup can force full damage, so a
later screenshot alone is not this proof.

```sh
cmake --build build --target post-windows-target-probe
python tests/nested/post_windows_target_evidence.py /tmp/post-windows-proof \
  --plugin build/hyprimate.so --probe build/post-windows-target-probe.so \
  --render-node /dev/dri/renderD128 --retained-footprint --retained-erase
```

The first-mirror test uses a separate opt-in capture client:

```sh
cmake -S . -B build -DBUILD_TESTING=ON -DHYPRIMATE_CAPTURE_HOLD_CLIENT=ON
cmake --build build --target post-windows-target-probe capture-hold-client
python tests/nested/first_mirror_evidence.py /tmp/first-mirror-proof \
  --plugin build/hyprimate.so --probe build/post-windows-target-probe.so \
  --client build/capture-hold-client --render-node /dev/dri/renderD128
```

Both control and repair use fresh private sessions and ordinary client
updates. The probe never writes the sampled backing or bypasses capture
permissions. It rejects missing native-copy, buffer identity, damage,
generation and first-destination receipts. The parked client fails on
denial or unsupported formats; the harness rejects placeholder pixels.

First qualify **source-free** material output. The GLES instance can render
an eligible ordinary package to a private alpha-bearing texture without a
borrowed `$source` or any compositor image. Packages declaring borrowed
inputs, wallpaper environment, blur, workspace capture, or window lifecycle
are excluded from this entry point. Replay uses committed timing and never
consumes a pending update. A failed live draw that might have mutated
simulation invalidates the instance instead of publishing it. This standalone
capability does not itself authorize a compositor source.

The [Bubble formation package](../examples/shaders/wasm-bubble-formation/)
uses this entry point in a private GLES target. It does not replace native
Bubble Open, publish detached records, or change capture admission.
Earlier private exclusion experiments do not establish capture exclusion for
ordinary output content. The stock Burn route instead permits its unprotected
source-free aftermath in output screencopy while excluding re-render passes,
as described above.

The original-wallpaper opt-in samples the selected source texture, not a
composite of all native Background roots and fadeouts. Exact native Burn ground
flakes would require a separately authorized lease of that post-wallpaper image.
Bubble refraction needs a different lower-scene lease cropped at the owner's
z-position, with validated UV/provenance and protection. Neither lease follows
from a screenshot of the live monitor or a GLSL UV clamp.

The two inputs can share a bounded crop primitive, not an admission rule.
Burn needs an executed checkpoint after Background roots and fadeouts,
before Bottom-layer composition. Bubble needs a checkpoint before the
matching owner's dim, decorations, blur and body, then a borrow scoped to
its later color transform (never its matte). `RENDER_POST_WALLPAPER` and
`RENDER_PRE_WINDOW` currently construct passes. Full damage alone is insufficient:
occlusion can still omit pixels behind an opaque owner. A positive lease
must prove that every filter tap was freshly populated in the actual
working color encoding and that the sampled layer cannot survive the
acquired submission.

The window GLES color route accepts a synchronous `Source::lower_scene` 2D
texture and `Source::lower_scene_uv` rectangle mapping window coordinates into
that texture. A zero texture makes `hypr_lower_scene_available` false;
`hypr_lower_scene` and `hypr_lower_scene_uv` are available to window lifecycle
output raster passes. The runtime rejects input/output aliasing, does not retain
the texture, and removes it from matte replay. The sampler itself does not
authorize an image.

Stock Hyprland has no compositor scene receipt or final capture exclusion
fence. Hyprimate offers a narrower, optional live input: for Open or Move on an
untransformed scale-1 output, queue a bounded pre-window copy, prevent
occlusion over that region, and require the whole crop to be repainted. The
stock provider checks the output, frame, target and visible scene policy and
rejects known export paths and protected windows, layers and fadeouts. It does
not replay or retain permission across frames. This is not a grant for
Close, detached output, or capture. See the
[stock witness](unified-runtime.md#stock-bubble-backdrop) for the distinction.

## Stock Hyprland host

`CHyprStockContinuationOutput` is the production host on stock Hyprland.
Native Bubble draws its wakes as ordinary pass elements. Package continuations
do not sample window pixels; those explicitly requesting original wallpaper
may borrow a validated source for a post-wallpaper render.

Evidence is recorded as `ContinuationEvidence::Stock` and is deliberately weaker
than the fence's:

| Class | Meaning |
| --- | --- |
| issued | a PostWallpaper or PostWindows pass element was added for this frame |
| executed | its draw ran in a live, real, non-capture, non-snapshot, non-read-only target on the intended monitor with the session unlocked |
| presented | the monitor's output present event arrived for that frame |

`composed` derives from `executed` and `queued`/`result` from `presented`. A
frame whose element did not run, or whose present did not arrive before the next
acquisition, fails closed and retires the output's scopes; nothing is rolled
back. Stock receipts are never cleanup or exclusion evidence, and a Stock
witness cannot satisfy a Fence-only path or the reverse.

Owner proof is the owner's own live, real animation draw in the same frame
(`CHyprWindowPort::continuation_owner_drew`); a sample whose owner did not draw
is discarded, never retimed. The host plans each continuation at its declared
post-wallpaper or post-windows stage and collects approved observations for a
later eligible tick. It acquires one submission per output per frame whenever
an owner binding, pending sample or scope exists, and keeps the output damaged
and scheduled while any retained work exists.

Placement: the wake lies under its owner while the owner draws and over the windows
after the owner is gone, as native's `CBubbleVestige::queue_under` does. At
`RENDER_PRE_WINDOW` the host queues one pass element ahead of each owner window that
has a live binding. When that element runs, only that owner's under-owner draws paint;
any under-owner draw whose owner did not render this frame is skipped at the end of the
frame, never retimed. Detach is published once per producer for owners not rendered in a
frame, so the package moves its wake post-windows. Stock evidence is still only
issued/executed/presented, never cleanup or exclusion evidence.

Damage: the host damages the union of the clips painted this frame plus the previous
footprint (and a 96 px margin) per monitor, not the whole output, and schedules a frame
only while work is retained. The first frame of a wake damages the whole output once.
Growth beyond the margin is clipped for one frame. In the private VKMS witness the
compositor-side measurement (`[hyprimate] stock damage` lines, 1280x960) was a mean of
7.0% of the output over 125 painting frames (p50 5.9%, 2 whole-output frames), where the
previous behavior damaged the whole output on each of them; there are no damage frames
after retirement.

Lower-rate simulation was measured and dropped. Replaying the committed layer between
~30 Hz ticks matched full rate imperceptibly in the parity harness (worst max 57/255,
mean <= 0.034, p99.9 <= 8, <= 0.1% over 8/255, 45 of 123 frames replayed, Mesa
large_output p50 0.724 -> 0.353 ms), but in the stock witness a scope in a replaying
run intermittently stopped ticking after its owner closed and never delivered its
terminal notice (about 1 attempt in 3 passed). With replay off, 7 of 8 attempts passed.
The stock host therefore simulates every frame.

Bubble v1 limits: rotated outputs and capture or mirror contexts draw nothing.
A stalled tick advances the simulation by at most 0.25 s instead of catching
up. A host that cannot take a sample drops that tick's wake samples and the
body keeps rendering. Burn's output screencopy behavior is described above.

Sampling and notices: each record carries its own progress, so the stock host
sends no per-sample Progress notice. The broker holds back the next packet while
a Progress or terminal notice is pending (they order against later data), but not
for OwnerDetached; sending a Progress notice every frame would have halved the
wake sampling rate. A consumer update may upload only the used whole-vertex prefix
of a mesh vertex buffer, and its draws must lie inside that prefix; uploading
the full capacity every tick cost most of the guest's per-frame time. Layers are
cleared only inside the draw's clip rectangle, because a host reads nothing
outside it.

### Native parity and draw time

`bubble-wake-parity-tests` renders the same deterministic wake scenarios through
the shipped native Bubble material (a footprint-sized layer) and through the
package screen (broker, `ContinuationConsumer`, real GL layers), then compares
premultiplied RGBA8 and times both with `glFinish`:

```
bubble-wake-parity-tests build/wasm-bubble/effect.json [--require-nvidia|--require-es30] \
    [--capture-dir DIR] [--skip-timing] [--report-only]
```

The visual gate is mean <= 0.25/255, p99.9 <= 4, at most 0.05% of pixels over
8/255 and an isolated maximum <= 32/255. The timing gate is p50 and p95 <= native + 0.10 ms (the package simulates in WASM
where native simulates in C++). The p95 gate was originally strict (p95 <= native);
it was relaxed at the user's decision because native's own p95 swings from 0.2 ms to
5 ms between runs, so a strict tail gate compares against noise. The visual gate is
unchanged. Visual parity is registered in ctest on NVIDIA and Mesa; the timing gate
is host-load sensitive and is run by hand.

Footprint layers: a draw's private layer is an image of its clip rounded up to whole
64-pixel tiles (so a wake that grows a few pixels a frame reuses its pooled image),
not an output-sized image. The guest still draws in output pixels: the runtime
points the layer's viewport at the footprint (the existing mapped-viewport path)
and the host composites the whole image at the clip origin, everything outside the
clip being transparent. A geometry's `destination` is that image rectangle in
output pixels and its `clip` the footprint inside it. The update pass, which draws
nothing, gets a 64x64 scratch. For the parity scenarios the peak draw layer fell
from the output size (1.23 MB at 640x480, 2.76 MB at scale 1.5, 14.7 MB at
2560x1440) to 0.07-0.39 MB (native's footprint layer: 0.03-0.28 MB).

Last measured (six scenarios: straight at scale 1.0 and 1.5, long trail,
edge clip, 2560x1440 output, curved with microbubbles): NVIDIA GeForce RTX 5060
Ti GLES 3.2 and Mesa llvmpipe GLES 3.0 all passed both gates. Package vs native
p50 was 0.62-2.4x on NVIDIA (at most +0.09 ms) with the package p95 below native
in every scenario, and 0.77-1.16x on llvmpipe. Worst pixel difference 23/255,
mean at most 0.0015/255, at most 0.014% of pixels over 8/255.

## Safety and evidence gates

Apply protection, session lock, output export/mirror, scope, and output retirement checks at both admission and deferred paint. Even source-free records can contain sensitive derived geometry; a shared guest store is appropriate only for mutually public records. If revoked data has already been mixed inseparably, invalidate the shared continuation instead of claiming selective erasure. Keep the current capture restrictions until explicit alternate transfers are proven safe.

Limit records and bytes at packet and output-tick granularity. Bound pending, committed, and in-flight state, including preparation/generation retention. Charge the store, geometry, staging, textures, and private targets to existing budgets and adapter-owned queues to a bounded runtime reservation. Reject admission instead of silently evicting active paint. Damage the union of old and new clipped footprints, including expiry, layer change, and denial. Schedule the final erase without another drag. Lock, disable, output replacement, reload, or unload must clear stale work without migrating it to a new generation.

1. Qualify manifest and source-free GLES behavior, render bounds, record validation, duplicate receipts, failures, and replay using both compute-capable GLES and actual GLES 3.0.
2. Qualify the broker against the fake-Port [`WindowAnimations` test harness](../tests/WindowAnimationsTests.cpp): post-apply approval, output and workspace scope, popup deduplication, owner cancellation, generation invalidation, bounded admission, and final erase.
3. Compare a deterministic Bubble drag followed by owner removal using the native wake solver/material. A stationary sibling crosses the trail and a Top-layer strip anchors the order. Verify source-free under-owner and orphan placement, fallback order, independent lifetime, and final erase using accepted revision receipts and real frames. This does not qualify refraction or Burn's sampled wallpaper.
