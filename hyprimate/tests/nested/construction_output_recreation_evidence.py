#!/usr/bin/env python3
"""Exercise native or packaged Construction during private output recreation.

Full-output screenshots are sampled while the output is removed/recreated and
through settlement. Output ownership, GPU resource release, and unsampled-frame
absence remain unverified unless attributable instrumentation exists.
"""
import argparse
from pathlib import Path
import hashlib
import json
import os
import re
import subprocess as sp
import tempfile
import threading
import time

from PIL import Image, ImageChops

import construction_evidence as evidence
from burn_evidence import until

EVENT = re.compile(r"\[hyprimate\] (?:construction|package-window) event=(open|native-seated|end) seed=(\d+) mono_ns=(\d+)(?: backend=(native|package))?")
RESOURCE = re.compile(r"\[hyprimate\] construction resources seed=\d+(?: \w+=\d+)+")
GPU_RESOURCE = re.compile(r"\[hyprimate\] gpu-resource backend=(?P<backend>native|package) scope=(?P<scope>\S+) event=(?P<event>\S+) .*? allocation_id=(?P<allocation_id>\d+) seed=(?P<seed>\d+) owner=(?P<owner>\S+)(?: |$)")


def group_gpu_resource_records(lines):
    groups = {}
    for line in lines:
        match = GPU_RESOURCE.search(line)
        if not match:
            continue
        key = (match["backend"], match["scope"], int(match["seed"]), int(match["allocation_id"]))
        group = groups.setdefault(key, {
            "backend": key[0], "scope": key[1], "seed": key[2],
            "allocation_id": key[3], "owners": [], "events": [],
        })
        owner = match["owner"]
        if owner not in group["owners"]:
            group["owners"].append(owner)
        group["events"].append(match["event"])
    return sorted(groups.values(), key=lambda row: (row["backend"], row["scope"], row["seed"], row["allocation_id"]))

DRAW = re.compile(r"\[hyprimate\] (?:construction|package-window) draw seed=(\d+) backend=(native|package) mono_ns=(\d+) monitor=([^ ]+) output_generation=(\d+) real_pass=1 site=([^ ]+) source_x=([-+0-9.eE]+) source_y=([-+0-9.eE]+) source_w=([-+0-9.eE]+) source_h=([-+0-9.eE]+)")
OWNER = re.compile(r"\[hyprimate\] (?:construction|package-window) ownership backend=(native|package) scope=(shared-cache|animation) event=(acquire|release|snapshot) seed=(\d+) owner=(\d+) live_owners=(\d+) resource_count=(\d+) mono_ns=(\d+)")
SECONDARY = "CONSTRUCTION-RECREATE-CONTROL"


def monitor(session, name):
    return next((row for row in json.loads(session.hc("-j", "monitors")) if row["name"] == name), None)


def capture(session, output, path):
    sp.run(["grim", "-l", "1", "-o", output, str(path)], env=session.env, check=True, timeout=10)
    return Image.open(path).convert("RGB")


class OutputFrameSampler:
    """Sample every available full-output frame; this is not presentation telemetry."""

    def __init__(self, session, output, folder, interval=0.1):
        self.session, self.output, self.folder, self.interval = session, output, folder, interval
        self.folder.mkdir(parents=True, exist_ok=False)
        self.stop_event = threading.Event()
        self.frames, self.failures = [], 0
        self.first_failure_ns = self.last_failure_ns = None
        self.thread = threading.Thread(target=self._sample, daemon=True)

    def _sample(self):
        next_sample = time.monotonic()
        while not self.stop_event.is_set():
            started_ns = time.monotonic_ns()
            path = self.folder / f"frame-{len(self.frames):06d}.png"
            try:
                image = capture(self.session, self.output, path)
            except (OSError, sp.SubprocessError):
                self.failures += 1
                self.first_failure_ns = self.first_failure_ns or started_ns
                self.last_failure_ns = time.monotonic_ns()
            else:
                self.frames.append({"path": path.name, "capture_start_ns": started_ns,
                                    "capture_end_ns": time.monotonic_ns(),
                                    "width": image.width, "height": image.height})
            next_sample += self.interval
            self.stop_event.wait(max(0, next_sample - time.monotonic()))

    def start(self):
        self.thread.start()
        self.session._construction_output_sampler = self

    def stop(self):
        self.stop_event.set()
        self.thread.join()
        if getattr(self.session, "_construction_output_sampler", None) is self:
            del self.session._construction_output_sampler
        gaps_ms = [(second["capture_start_ns"] - first["capture_start_ns"]) / 1_000_000
                   for first, second in zip(self.frames, self.frames[1:])]
        return {"output": self.output, "method": "grim full-output screenshots sampled at target cadence; not video or presentation telemetry",
                "continuous_video_captured": False,
                "target_interval_ms": self.interval * 1000, "frames": self.frames,
                "max_successful_frame_start_gap_ms": max(gaps_ms, default=None),
                "capture_failures": self.failures, "first_failure_ns": self.first_failure_ns,
                "last_failure_ns": self.last_failure_ns}


def package_identity_digest(manifest):
    root = manifest.parent.resolve(strict=True)
    manifest = manifest.resolve(strict=True)
    contents = {manifest.name: manifest.read_bytes()}

    def add_asset(path):
        if not isinstance(path, str):
            raise ValueError(f"package asset path must be a string: {path!r}")
        asset = (root / path).resolve(strict=True)
        if not asset.is_relative_to(root) or not asset.is_file():
            raise ValueError(f"package asset is outside manifest directory or not a file: {path}")
        contents[asset.relative_to(root).as_posix()] = asset.read_bytes()

    def collect(value):
        if isinstance(value, dict):
            for key, child in value.items():
                if key in ("path", "vertex", "fragment", "kernel"):
                    add_asset(child)
                elif key == "helpers":
                    if not isinstance(child, list):
                        raise ValueError("manifest helpers must be an array of package asset paths")
                    for helper in child:
                        add_asset(helper)
                else:
                    collect(child)
        elif isinstance(value, list):
            for child in value:
                collect(child)
    collect(json.loads(contents[manifest.name]))
    digest = hashlib.sha256()
    for name, data in sorted(contents.items()):
        encoded_name = name.encode("utf-8")
        digest.update(len(encoded_name).to_bytes(8, "big"))
        digest.update(encoded_name)
        digest.update(len(data).to_bytes(8, "big"))
        digest.update(data)
    return digest.hexdigest(), sorted(contents)


def _run(session, duration, backend, manifest):
    primary = session.output
    rule = f'hl.monitor({{output={json.dumps(SECONDARY)},mode="640x480@60",position="1280x0",scale=1}})'
    session.hc("eval", rule)
    if session.hc("output", "create", "wayland", SECONDARY) != "ok":
        raise RuntimeError("secondary output creation failed")
    session.hc("eval", rule)
    until(lambda: monitor(session, SECONDARY), session.hypr)
    session.hc("dispatch", f'hl.dsp.focus({{monitor={json.dumps(primary)}}})')
    if backend == "native":
        session.options(True, duration)
    else:
        selection = 'effect=' + json.dumps(str(manifest))
        duration_field = ',effect_duration=' + str(int(duration * 1000))
        config = ('hl.config({plugin={hyprimate={workspace={enabled=false},window={'
                  'enabled=true,style="construction",movement={enabled=false},'
                  'open={enabled=true,' + selection + duration_field + '},'
                  'close={enabled=false}}}}})')
        session.hc("eval", config)
        selected = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:open:effect'))
        if selected.get('str') != str(manifest):
            raise RuntimeError(('package effect selection not applied', selected))
        selected_duration = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:open:effect_duration'))
        if float(selected_duration.get('float', selected_duration.get('int', 0))) != float(int(duration * 1000)):
            raise RuntimeError(('package effect duration not applied', selected_duration))
    time.sleep(.5)
    ident = 10
    old_monitor = monitor(session, primary)
    control_path = session.out / "primary-before-effect.png"
    capture(session, primary, control_path)
    compositor_log = session.out / "hyprland.log"
    lifecycle_log = session.instance_log if backend == "native" else compositor_log
    lifecycle_offset = lifecycle_log.stat().st_size
    draw_offset = compositor_log.stat().st_size
    session.send("open", ident, width=800, height=550, construction="installation")
    client = until(lambda: session.lookup(ident), session.scene)
    protection = session.hc("getprop", "address:" + client["address"], "no_screen_share")
    if protection != "false":
        raise RuntimeError(("unexpected effective capture protection", protection))

    def activation_receipt():
        with lifecycle_log.open(errors="replace") as log:
            log.seek(lifecycle_offset)
            opened = next((m for m in EVENT.finditer(log.read()) if m.group(1) == "open"), None)
        if opened and (opened.group(4) or "native") != backend:
            return None
        return opened

    activation = until(activation_receipt, session.hypr)
    seed = int(activation.group(2))
    activation_ns = int(activation.group(3))
    control = Image.open(control_path).convert("RGB")
    def first_draw_receipt():
        with compositor_log.open(errors="replace") as log:
            log.seek(draw_offset)
            text = log.read()
        return next((dict(seed=int(m[1]), backend=m[2], mono_ns=int(m[3]), monitor=m[4],
                          output_generation=int(m[5]), site=m[6])
                     for m in DRAW.finditer(text) if int(m[1]) == seed and m[2] == backend
                     and m[4] == primary and int(m[3]) >= activation_ns), None)
    pre_receipt = until(first_draw_receipt, session.hypr)
    with compositor_log.open(errors="replace") as log:
        log.seek(draw_offset)
        text = log.read()
    pre_draws = [dict(seed=int(m[1]), backend=m[2], mono_ns=int(m[3]), monitor=m[4],
                      output_generation=int(m[5]), site=m[6])
                  for m in DRAW.finditer(text) if int(m[1]) == seed and m[2] == backend
                  and m[4] == primary and int(m[3]) >= activation_ns]
    if not pre_draws:
        raise RuntimeError(("no attributable real-pass draw before output removal", seed, backend))
    sampler = OutputFrameSampler(session, primary, session.out / "output-samples")
    sampler.start()
    removal_request_ns = time.monotonic_ns()
    if session.hc("output", "remove", primary) != "ok":
        raise RuntimeError("primary output removal failed")
    until(lambda: not monitor(session, primary), session.hypr)
    output_disappearance_ns = time.monotonic_ns()
    mode = f'{old_monitor["width"]}x{old_monitor["height"]}@{old_monitor["refreshRate"]:.3f}'
    position = f'{old_monitor["x"]}x{old_monitor["y"]}'
    session.hc("eval", f'hl.monitor({{output={json.dumps(primary)},mode={json.dumps(mode)},position={json.dumps(position)},scale={old_monitor["scale"]}}})')
    output_creation_request_ns = time.monotonic_ns()
    if session.hc("output", "create", "wayland", primary) != "ok":
        raise RuntimeError("primary output recreation failed")
    session.hc("eval", f'hl.monitor({{output={json.dumps(primary)},mode={json.dumps(mode)},position={json.dumps(position)},scale={old_monitor["scale"]}}})')
    recreated = until(lambda: monitor(session, primary), session.hypr)
    recreated_ns = time.monotonic_ns()
    def recreated_draw_receipt():
        text = compositor_log.read_text(errors="replace")[draw_offset:]
        return [dict(seed=int(m[1]), backend=m[2], mono_ns=int(m[3]), monitor=m[4],
                     output_generation=int(m[5]), site=m[6])
                for m in DRAW.finditer(text) if int(m[1]) == seed and m[2] == backend
                and m[4] == primary and int(m[3]) > recreated_ns]
    recreated_draws = []
    for _ in range(60):
        recreated_draws = recreated_draw_receipt()
        if recreated_draws:
            break
        time.sleep(.05)
    recreated_path = session.out / "primary-recreated-during-effect.png"
    recreated_image = capture(session, primary, recreated_path)
    secondary_path = session.out / "secondary-after-recreation.png"
    capture(session, SECONDARY, secondary_path)
    visible_difference = ImageChops.difference(recreated_image, control).getbbox()
    close_request_ns = time.monotonic_ns()
    session.send("close", ident)
    until(lambda: not session.lookup(ident), session.scene)
    client_closed_ns = time.monotonic_ns()
    time.sleep(max(.4, duration + .2))
    settled_path = session.out / "primary-settled.png"
    capture(session, primary, settled_path)
    time.sleep(0.2)  # Ensure at least one full-output sample falls beyond the settle threshold.
    frame_sampling = sampler.stop()
    evidence.save(session.out / "output-frame-samples.json", frame_sampling)
    lifecycle_text = lifecycle_log.read_text(errors="replace")[lifecycle_offset:]
    scoped = [dict(event=m.group(1), seed=int(m.group(2)), mono_ns=int(m.group(3)),
                   backend=m.group(4) or "native")
              for m in EVENT.finditer(lifecycle_text) if int(m.group(2)) == seed
              and (m.group(4) or "native") == backend]
    before_request_events = [event for event in scoped if event["mono_ns"] < removal_request_ns]
    lifecycle_open_before_request = any(event["event"] == "open" for event in before_request_events)
    lifecycle_end_before_request = any(event["event"] == "end" and
                                      event["mono_ns"] <= removal_request_ns for event in scoped)
    lifecycle_open_without_end = lifecycle_open_before_request and not lifecycle_end_before_request
    lifecycle_end_before_disappearance = any(event["event"] == "end" and
                                             event["mono_ns"] <= output_disappearance_ns for event in scoped)
    receipt_age_at_remove_request_ms = (removal_request_ns - pre_draws[-1]["mono_ns"]) / 1_000_000 if pre_draws else None
    receipt_age_at_disappearance_ms = (output_disappearance_ns - pre_draws[-1]["mono_ns"]) / 1_000_000 if pre_draws else None
    receipt_near_request = bool(pre_draws and 0 <= receipt_age_at_remove_request_ms <= 100)
    receipt_near_disappearance = bool(pre_draws and 0 <= receipt_age_at_disappearance_ms <= 100)
    active_at_remove_request = bool(lifecycle_open_before_request and receipt_near_request and not lifecycle_end_before_request)
    active_at_disappearance = bool(lifecycle_open_before_request and receipt_near_disappearance and not lifecycle_end_before_disappearance)
    records = [line for line in lifecycle_text.splitlines() if RESOURCE.search(line) and f"seed={seed} " in line]
    draw_text = compositor_log.read_text(errors="replace")[draw_offset:]
    gpu_resource_records, gpu_resource_unassociated_shared_cache_records = [], []
    for line in draw_text.splitlines():
        match = GPU_RESOURCE.search(line)
        if not match or match["backend"] != backend:
            continue
        event_seed = int(match["seed"])
        if event_seed == seed:
            gpu_resource_records.append(line)
        elif backend == "native" and event_seed == 0 and match["scope"] == "renderer-owned-shared-cache":
            gpu_resource_unassociated_shared_cache_records.append(line)
    gpu_resource_events_by_allocation = group_gpu_resource_records(gpu_resource_records)
    gpu_resource_unassociated_shared_cache_events_by_allocation = group_gpu_resource_records(
        gpu_resource_unassociated_shared_cache_records)
    all_draws = [dict(seed=int(m[1]), backend=m[2], mono_ns=int(m[3]), monitor=m[4],
                      output_generation=int(m[5]), site=m[6])
                 for m in DRAW.finditer(draw_text) if int(m[1]) == seed]
    removal_window_draws = [draw for draw in all_draws
                            if removal_request_ns <= draw["mono_ns"] < output_disappearance_ns]
    after_disappearance_draws = [draw for draw in all_draws
                                 if output_disappearance_ns <= draw["mono_ns"] < output_creation_request_ns]
    create_to_monitor_ready_draws = [draw for draw in all_draws
                                     if output_creation_request_ns <= draw["mono_ns"] < recreated_ns]
    end_times = [event["mono_ns"] for event in scoped if event["event"] == "end"]
    stale_draws_after_end = [draw for draw in all_draws if end_times and draw["mono_ns"] > max(end_times)]
    lifecycle_termination_observed = bool(end_times)
    end_after_request = (any(event["mono_ns"] >= removal_request_ns for event in scoped if event["event"] == "end")
                         if lifecycle_termination_observed else None)
    end_after_disappearance = (any(event["mono_ns"] >= output_disappearance_ns for event in scoped if event["event"] == "end")
                               if lifecycle_termination_observed else None)
    stale_draw_check_status = ("stale-draw-observed" if stale_draws_after_end else
                               "no-post-end-receipts" if end_times else "unverified-no-lifecycle-end")
    settled_matches_control = ImageChops.difference(Image.open(settled_path).convert("RGB"), control).getbbox() is None
    settled_image = Image.open(settled_path).convert("RGB")
    post_client_close_frame_comparisons = []
    for frame in frame_sampling["frames"]:
        if frame["capture_start_ns"] < client_closed_ns:
            continue
        frame_path = session.out / "output-samples" / frame["path"]
        bbox = ImageChops.difference(Image.open(frame_path).convert("RGB"), settled_image).getbbox()
        post_client_close_frame_comparisons.append({"path": frame["path"],
                                                    "capture_start_ns": frame["capture_start_ns"],
                                                    "matches_settled": bbox is None, "difference_bbox": bbox,
                                                    "comparison_isolated": False})
    post_close_settle_ns = close_request_ns + int(max(0.4, duration + 0.2) * 1_000_000_000)
    post_close_settle_frames = []
    for frame in frame_sampling["frames"]:
        if frame["capture_start_ns"] < post_close_settle_ns:
            continue
        frame_path = session.out / "output-samples" / frame["path"]
        bbox = ImageChops.difference(Image.open(frame_path).convert("RGB"), settled_image).getbbox()
        post_close_settle_frames.append({"path": frame["path"],
                                         "capture_start_ns": frame["capture_start_ns"],
                                         "matches_settled": bbox is None, "difference_bbox": bbox})
    ownership_text = compositor_log.read_text(errors="replace")
    ownership_records = [dict(backend=m[1], scope=m[2], event=m[3], seed=int(m[4]), owner=int(m[5]),
                              live_owners=int(m[6]), resource_count=int(m[7]), mono_ns=int(m[8]))
                         for m in OWNER.finditer(ownership_text)
                         if m[1] == backend and (int(m[4]) == seed or (backend == "native" and int(m[4]) == 0))]
    scope = "animation" if backend == "package" else "shared-cache"
    if backend == "package":
        animation_releases = [record["mono_ns"] for record in ownership_records
                              if record["scope"] == "animation" and record["event"] == "release" and record["seed"] == seed]
        retired_ns = max(animation_releases, default=None)
    else:
        retired_ns = max(end_times, default=None)
    post_end_snapshots = [record for record in ownership_records
                          if record["scope"] == scope and record["event"] == "snapshot"
                          and record["seed"] == seed and retired_ns is not None and record["mono_ns"] >= retired_ns]
    latest_owner_snapshot = max(post_end_snapshots, key=lambda record: record["mono_ns"], default=None)
    animation_owners_balanced = None
    if backend == "package":
        scoped_owner_events = [record for record in ownership_records
                               if record["scope"] == "animation" and record["seed"] == seed]
        acquired, released = {}, {}
        for record in scoped_owner_events:
            counts = acquired if record["event"] == "acquire" else released if record["event"] == "release" else None
            if counts is not None:
                counts[record["owner"]] = counts.get(record["owner"], 0) + 1
        animation_owners_balanced = bool(acquired and acquired == released)
        if not scoped_owner_events:
            owner_counter_status = "unverified-no-target-animation-owner-events"
        elif acquired != released:
            owner_counter_status = "target-animation-owner-imbalance-observed"
        elif not latest_owner_snapshot:
            owner_counter_status = "target-animation-owners-balanced-global-snapshot-unavailable"
        else:
            owner_counter_status = "target-animation-owners-balanced-global-count-reported-separately"
    elif latest_owner_snapshot:
        owner_counter_status = "shared-cache-snapshot-only-not-per-seed"
    else:
        owner_counter_status = "unverified-no-shared-cache-snapshot"
    return {
        "status": "observed", "backend": backend, "manifest": str(manifest) if manifest else None,
        "scope": "private nested Construction output removal/recreation", "seed": seed,
        "lifecycle_open_before_remove_request": lifecycle_open_before_request,
        "lifecycle_open_without_end_before_request": lifecycle_open_without_end,
        "active_at_remove_request": active_at_remove_request,
        "active_at_disappearance": active_at_disappearance,
        "receipt_near_remove_request_age_ms": receipt_age_at_remove_request_ms,
        "receipt_age_at_disappearance_ms": receipt_age_at_disappearance_ms,
        "lifecycle_end_before_remove_request": lifecycle_end_before_request,
        "lifecycle_end_before_output_disappearance": lifecycle_end_before_disappearance,
        "scene_change_bbox_against_pre_effect_control_not_effect_isolation": visible_difference,
        "old_output": old_monitor, "recreated_output": recreated,
        "captures": [str(path.name) for path in (control_path, recreated_path, secondary_path, settled_path)],
        "output_frame_sampling": {"sidecar": "output-frame-samples.json",
                                 "method": frame_sampling["method"],
                                 "target_interval_ms": frame_sampling["target_interval_ms"],
                                 "continuous_video_captured": frame_sampling["continuous_video_captured"],
                                 "max_successful_frame_start_gap_ms": frame_sampling["max_successful_frame_start_gap_ms"],
                                 "successful_frames": len(frame_sampling["frames"]),
                                 "capture_failures": frame_sampling["capture_failures"],
                                 "first_failure_ns": frame_sampling["first_failure_ns"],
                                 "last_failure_ns": frame_sampling["last_failure_ns"]},
        "post_client_close_sample_frames_compared_to_settled_output": post_client_close_frame_comparisons,
        "post_client_close_sample_mismatch_count": sum(not sample["matches_settled"] for sample in post_client_close_frame_comparisons),
        "post_client_close_comparison_scope": "Non-isolated: samples start after client unmap, but the close effect and other compositor content can still differ from the settled image.",
        "close_request_mono_ns": close_request_ns,
        "client_closed_mono_ns": client_closed_ns,
        "post_close_settle_threshold_mono_ns": post_close_settle_ns,
        "post_close_settle_sample_frames": post_close_settle_frames,
        "post_close_settle_sample_mismatch_count": sum(not sample["matches_settled"] for sample in post_close_settle_frames),
        "draw_receipt_coverage": "Successful Construction style submission receipts only: native drawn=true real non-capture/non-blur pass matching state monitor; package successful renderer branch real non-capture/non-blur pass. Not every output submission or compositor presentation.",
        "events_for_seed": scoped, "draw_receipts_for_seed": all_draws,
        "output_remove_request_mono_ns": removal_request_ns,
        "output_disappearance_mono_ns": output_disappearance_ns,
        "output_recreated_mono_ns": recreated_ns,
        "output_creation_request_mono_ns": output_creation_request_ns,
        "output_monitor_ready_mono_ns": recreated_ns,
        "lifecycle_termination_observed": lifecycle_termination_observed,
        "lifecycle_end_after_remove_request": end_after_request,
        "lifecycle_end_after_disappearance": end_after_disappearance,
        "stale_draws_after_end": stale_draws_after_end, "stale_draw_check_status": stale_draw_check_status,
        "removal_request_to_disappearance_draw_receipts": removal_window_draws,
        "after_disappearance_before_create_request_draw_receipts": after_disappearance_draws,
        "create_request_to_monitor_ready_draw_receipts_unclassified": create_to_monitor_ready_draws,
        "pre_monitor_ready_interval_note": "Receipts from output creation request until monitor-ready are reported separately but unclassified because the monitor name/pointer is not an authoritative output incarnation.",
        "post_recreation_draw_observed": bool(recreated_draws),
        "output_instance_changed": any(d["output_generation"] != pre_draws[-1]["output_generation"] for d in recreated_draws),
        "output_instance_attribution": "unverified; output_generation is a live monitor pointer, not an authoritative lifecycle epoch",
        "post_recreation_draw_receipts": recreated_draws,
        "settled_matches_pre_effect_control": settled_matches_control,
        "resource_records_for_seed": records,
        "gpu_resource_records_for_seed": gpu_resource_records,
        "gpu_resource_events_by_allocation": gpu_resource_events_by_allocation,
        "gpu_resource_unassociated_shared_cache_records": gpu_resource_unassociated_shared_cache_records,
        "gpu_resource_unassociated_shared_cache_events_by_allocation": gpu_resource_unassociated_shared_cache_events_by_allocation,
        "gpu_resource_shared_cache_attribution_note": "Native renderer-owned-shared-cache events with seed=0 are process-wide and unassociated with the target animation; do not attribute those allocation IDs to this animation. Target-seed snapshot rows remain separate and backend-global.",
        "gpu_resource_accounting_scope_note": "gpu-resource events account only logged Construction-owned C++ objects; accounting_complete=0 is deliberate. allocate records GL name generation; storage-request associates requested texture/buffer size with that allocation_id, not vendor-resident bytes; delete-request records an issued GL delete call, not driver completion or immediate reclamation; delete-unavailable means no delete was issued and the ID remains outstanding/unverified; snapshot counters are backend-global, not per-owner. Coverage-gap events identify excluded resources. Compositor-pooled borrowed resources, package shared-program/Instance GL paths, GL shader-helper internals, and physical VRAM/residency are outside intercepted scope. Counts are backend totals for logged objects, not per-owner or hardware totals; correlate allocation_id and scope. Native events include renderer-owned material/program objects; package events cover only the window-owned close snapshot. EGL display/context pointers are logged and context is labeled borrowed.",
        "ownership_records_relevant_to_seed": ownership_records,
        "ownership_snapshot_after_target_release": latest_owner_snapshot,
        "package_animation_owner_balance_observed": animation_owners_balanced,
        "package_global_live_owners_after_target_release": latest_owner_snapshot["live_owners"] if backend == "package" and latest_owner_snapshot else None,
        "package_global_resource_count_after_target_release": latest_owner_snapshot["resource_count"] if backend == "package" and latest_owner_snapshot else None,
        "owner_counter_status": owner_counter_status,
        "owner_counter_scope_note": "Acquire/release balance is per matching seed and owner id; snapshot live_owners/resource_count are backend-global; all count C++ owner objects, not GL names/bytes, pools, or driver allocations",
        "ownership_leak_and_stale_draw_verdict": "stale-draw-observed" if stale_draws_after_end else "unverified",
        "unverified": [
            "Receipt output_generation token is the live monitor object address, not an authoritative lifecycle epoch; address reuse cannot be ruled out.",
            "Owner counters cover C++ renderer/instance objects only, not GL names/bytes, borrowed pools, or driver allocations.",
            "Draw receipts cover emitted diagnostics only and cannot rule out unlogged frames between receipts.",
            "GPU resource accounting is incomplete: delete requests do not prove reclamation, delete-unavailable IDs remain outstanding/unverified, backend snapshots are not per-owner, and borrowed compositor pools, package shared-program/Instance paths, GL shader-helper internals, and physical VRAM/residency are outside instrumentation."],
        "verdict": "unverified",
    }


def run(session, duration, backend, manifest):
    try:
        return _run(session, duration, backend, manifest)
    finally:
        sampler = getattr(session, "_construction_output_sampler", None)
        if sampler is not None:
            sampler.stop()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--plugin", type=Path, required=True)
    parser.add_argument("--backend", choices=("native", "package"), required=True)
    parser.add_argument("--manifest", type=Path, help="required for --backend package")
    parser.add_argument("--expected-package-digest", help="required caller-supplied SHA-256 of package manifest and referenced assets")
    parser.add_argument("--duration", type=float, default=2.5)
    args = parser.parse_args()
    if args.duration <= 0:
        parser.error("--duration must be positive")
    if args.backend == "package" and not args.manifest:
        parser.error("--manifest is required for --backend package")
    if args.backend == "package" and not args.expected_package_digest:
        parser.error("--expected-package-digest is required for --backend package")
    if args.backend == "native" and args.expected_package_digest:
        parser.error("--expected-package-digest is only valid for --backend package")
    if args.expected_package_digest and not re.fullmatch(r"[0-9a-fA-F]{64}", args.expected_package_digest):
        parser.error("--expected-package-digest must be 64 hexadecimal characters")

    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True) if args.manifest else None
    expected_package_digest = args.expected_package_digest.lower() if args.expected_package_digest else None
    observed_package_digest = None
    package_digest_files = []
    if manifest:
        try:
            observed_package_digest, package_digest_files = package_identity_digest(manifest)
        except (OSError, ValueError, json.JSONDecodeError) as exc:
            parser.error(f"could not hash package manifest and referenced assets: {exc}")
        if observed_package_digest != expected_package_digest:
            parser.error(f"package digest mismatch: expected {expected_package_digest}, observed {observed_package_digest}")

    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    evidence.save(out / "output-recreation.json", {"status": "not-run", "verdict": "unverified",
                  "backend": args.backend, "reason": "capture has not completed"})
    with tempfile.TemporaryDirectory(prefix="c.", dir="/tmp") as tmp:
        session = evidence.Session(Path(tmp), out, plugin, evidence.recorder_path(os.environ.get("WF_RECORDER")), capture_boot=False)
        session.env["HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE"] = "1"
        try:
            session.boot()
            result = run(session, args.duration, args.backend, manifest)
        except Exception as exc:
            evidence.save(out / "output-recreation.json", {"status": "unavailable", "verdict": "unverified",
                          "backend": args.backend, "error": str(exc)})
            raise
        finally:
            session.cleanup()

        if manifest:
            try:
                post_run_digest, post_run_files = package_identity_digest(manifest)
            except (OSError, ValueError, json.JSONDecodeError) as exc:
                post_run_digest, post_run_files = None, []
                result["unverified"].append(f"Package bundle could not be rehashed after capture: {exc}")
            result["package_bundle_digest"] = {
                "manifest_path": str(manifest),
                "expected_sha256": expected_package_digest,
                "observed_sha256_before_run": observed_package_digest,
                "observed_sha256_after_run": post_run_digest,
                "matches_caller_supplied_digest_before_run": observed_package_digest == expected_package_digest,
                "content_unchanged_during_run": post_run_digest == observed_package_digest,
                "files_hashed": package_digest_files,
                "files_after_run": post_run_files,
                "provenance": "caller-supplied digest; trusted Construction package origin not verified",
            }
            result["unverified"].append("Bundle digest consistency does not verify trusted Construction package provenance.")

        log = "\n".join(p.read_text(errors="replace") for p in (out / "hyprland.log", out / "private-hyprland.log") if p.is_file())
        result["driver_log"] = [line for line in log.splitlines() if re.search(r"\b(Vendor|Renderer|GL version):", line)]
        result["resource_log"] = sorted(set(line for line in log.splitlines()
                                                if RESOURCE.search(line) or GPU_RESOURCE.search(line)))
        evidence.save(out / "output-recreation.json", result)
    print(out / "output-recreation.json")


if __name__ == "__main__":
    main()
