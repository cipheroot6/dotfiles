#!/usr/bin/env python3
"""Run a same-process Construction output-recreation soak in a private compositor.

Captures active native/package removal and recreation, a new real-pass effect on
_each_ recreated output, matched effect-free output cycles, process/device memory,
tracked owner/GL receipts, and selected human-review video. This is evidence, not
a human visual-review verdict or proof of physical VRAM reclamation.
"""

import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess as sp
import sys
import tempfile
import threading
import time

from PIL import ImageChops

import construction_evidence as evidence
import construction_output_recreation_evidence as recreation
from burn_evidence import until

HERE = Path(__file__).resolve().parent
TARGET_GPU = {"index": "0", "name": "NVIDIA GeForce RTX 2070 SUPER",
              "pci_bus_id": "00000000:04:00.0", "uuid": "GPU-72822042-9b5e-04cb-7877-9fa0feb50ea0",
              "card": "/dev/dri/card3", "render_node": "/dev/dri/renderD130",
              "kwin_device_env": r"/dev/dri/by-path/pci-0000\:04\:00.0-card"}



def save(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n")


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def read_since(path, offset):
    if not path.is_file():
        return ""
    with path.open(errors="replace") as stream:
        stream.seek(offset)
        return stream.read()


def lifecycle_events(text, backend, seed=None):
    events = []
    for match in recreation.EVENT.finditer(text):
        event_backend = match.group(4) or "native"
        if event_backend != backend or (seed is not None and int(match.group(2)) != seed):
            continue
        events.append({"event": match.group(1), "seed": int(match.group(2)),
                       "mono_ns": int(match.group(3)), "backend": event_backend})
    return events


def draw_receipts(text, backend, seed, output, since_ns=0):
    return [
        {"seed": int(match[1]), "backend": match[2], "mono_ns": int(match[3]),
         "monitor": match[4], "output_generation": int(match[5]), "site": match[6]}
        for match in recreation.DRAW.finditer(text)
        if int(match[1]) == seed and match[2] == backend and match[4] == output
        and int(match[3]) >= since_ns
    ]


def configure_backend(session, backend, duration, manifest):
    if backend == "native":
        session.options(True, duration)
        return
    selected = 'effect=' + json.dumps(str(manifest))
    duration_field = ',effect_duration=' + str(int(duration * 1000))
    config = ('hl.config({plugin={hyprimate={workspace={enabled=false},window={'
              'enabled=true,style="construction",movement={enabled=false},'
              'open={enabled=true,' + selected + duration_field + '},'
              'close={enabled=false}}}}})')
    session.hc("eval", config)
    for key, expected in (("plugin:hyprimate:window:open:effect", str(manifest)),):
        actual = json.loads(session.hc("-j", "getoption", key))
        if actual.get("str") != expected:
            raise RuntimeError(("package effect selection not applied", key, actual))
    actual = json.loads(session.hc("-j", "getoption", "plugin:hyprimate:window:open:effect_duration"))
    actual_duration = float(actual.get("float", actual.get("int", 0)))
    if actual_duration != float(int(duration * 1000)):
        raise RuntimeError(("package effect duration not applied", actual))


def set_idle(session):
    session.hc("eval", "hl.config({plugin={hyprimate={window={enabled=false}}}})")
    actual = json.loads(session.hc("-j", "getoption", "plugin:hyprimate:window:enabled"))
    enabled = actual.get("int", actual.get("bool"))
    if enabled not in (0, False):
        raise RuntimeError(("window effect did not disable for idle control", actual))
    return {"verified": True, "enabled": enabled, "raw": actual}

def read_gpu():
    result = {"devices": [], "compute_apps": None, "errors": []}
    devices = sp.run(
        ["nvidia-smi", "--query-gpu=index,name,uuid,memory.used,utilization.gpu",
         "--format=csv,noheader,nounits"], text=True, capture_output=True, timeout=8,
    )
    if devices.returncode == 0:
        for row in csv.reader(devices.stdout.splitlines(), skipinitialspace=True):
            if len(row) >= 5:
                result["devices"].append({"index": row[0].strip(), "name": row[1].strip(),
                                          "uuid": row[2].strip(), "memory_used_mib": row[3].strip(),
                                          "utilization_gpu_pct": row[4].strip()})
    else:
        result["errors"].append(devices.stderr.strip() or devices.stdout.strip())
    apps = sp.run(
        ["nvidia-smi", "--query-compute-apps=pid,used_memory,gpu_uuid",
         "--format=csv,noheader,nounits"], text=True, capture_output=True, timeout=8,
    )
    if apps.returncode == 0:
        result["compute_apps"] = []
        for row in csv.reader(apps.stdout.splitlines(), skipinitialspace=True):
            if len(row) >= 3:
                result["compute_apps"].append({"pid": row[0].strip(),
                                               "used_memory_mib": row[1].strip(),
                                               "gpu_uuid": row[2].strip()})
    else:
        result["errors"].append(apps.stderr.strip() or apps.stdout.strip())
    return result


class ProcessAndGpuSampler:
    """Correlate private compositor mappings and device-global NVIDIA samples."""

    def __init__(self, pid, interval=1.0):
        self.pid, self.interval = pid, interval
        self.samples = []
        self.lock = threading.Lock()
        self.context = {"backend": None, "phase": "setup", "cycle": None}
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self._loop, daemon=True)

    def set_context(self, backend, phase, cycle=None):
        with self.lock:
            self.context = {"backend": backend, "phase": phase, "cycle": cycle}

    def _take(self, kind):
        with self.lock:
            context = dict(self.context)
        sample = {**context, "kind": kind, "mono_ns": time.monotonic_ns(),
                  "compositor_pid": self.pid}
        try:
            values = {}
            for line in Path(f"/proc/{self.pid}/smaps_rollup").read_text().splitlines():
                fields = line.split()
                if fields and fields[0].rstrip(":") in ("Rss", "Pss", "Private_Clean", "Private_Dirty"):
                    values[fields[0].rstrip(":").lower() + "_kib"] = int(fields[1])
            sample["process_memory"] = values
        except (OSError, ValueError, IndexError) as exc:
            sample["process_memory_error"] = str(exc)
        try:
            sample["nvidia"] = read_gpu()
        except (OSError, sp.SubprocessError) as exc:
            sample["nvidia_error"] = str(exc)
        with self.lock:
            self.samples.append(sample)
        return sample

    def checkpoint(self, phase, backend=None, cycle=None):
        self.set_context(backend, phase, cycle)
        return self._take("matched-checkpoint")

    def _loop(self):
        deadline = time.monotonic()
        while not self.stop_event.is_set():
            self._take("interval")
            deadline += self.interval
            self.stop_event.wait(max(0, deadline - time.monotonic()))

    def start(self):
        self.thread.start()

    def stop(self):
        self.stop_event.set()
        self.thread.join()


def recorder_start(session, path, log_path):
    recorder = evidence.recorder_path(os.environ.get("WF_RECORDER"))
    process = session.start(log_path, [str(recorder), "-y", "-o", session.output,
                                     "-c", "libx264", "-p", "crf=16",
                                     "-p", "preset=ultrafast", "-p", "threads=2",
                                     "-f", path])
    started = time.monotonic()
    deadline = started + 1.5
    while time.monotonic() < deadline and process.poll() is None:
        if time.monotonic() - started >= 0.25:
            return process
        time.sleep(0.05)
    startup_error = None
    try:
        evidence.stop(process, signal.SIGTERM)
    except Exception as exc:
        startup_error = str(exc)
    raise RuntimeError(("recorder did not initialize a video stream", str(log_path), process.returncode, startup_error))


def recorder_stop(process, path):
    evidence.stop(process, signal.SIGINT)
    if not path.is_file() or path.stat().st_size == 0:
        raise RuntimeError(("recording produced no file", str(path), process.returncode))
    probe = sp.run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                    "-show_frames", "-show_entries",
                    "stream=codec_name,width,height,duration:frame=best_effort_timestamp_time",
                    "-of", "json", str(path)], text=True, capture_output=True,
                   check=True, timeout=20)
    result = json.loads(probe.stdout)
    streams = result.get("streams", [])
    if not streams:
        raise RuntimeError(("recording has no video stream", str(path), process.returncode))
    points = [float(frame["best_effort_timestamp_time"])
              for frame in result.get("frames", [])
              if "best_effort_timestamp_time" in frame]
    if len(points) < 2:
        raise RuntimeError(("recording has fewer than two decodable video frames", str(path), process.returncode))
    gaps_ms = [(b - a) * 1000 for a, b in zip(points, points[1:])]
    return {**streams[0], "recorded_frames": len(points),
            "recorder_exit_code": process.returncode,
            "max_recorded_timestamp_gap_ms": max(gaps_ms, default=None),
            "pts_first_seconds": points[0], "pts_last_seconds": points[-1]}


def ensure_secondary(session):
    rule = f'hl.monitor({{output={json.dumps(recreation.SECONDARY)},mode="640x480@60",position="1280x0",scale=1}})'
    session.hc("eval", rule)
    if session.hc("output", "create", "wayland", recreation.SECONDARY) != "ok":
        raise RuntimeError("secondary control output creation failed")
    session.hc("eval", rule)
    until(lambda: recreation.monitor(session, recreation.SECONDARY), session.hypr)
    session.hc("dispatch", f'hl.dsp.focus({{monitor={json.dumps(session.output)}}})')


def recreate_output(session, primary, old_monitor, receipt):
    receipt["remove_request_mono_ns"] = time.monotonic_ns()
    if session.hc("output", "remove", primary) != "ok":
        raise RuntimeError("primary output removal failed")
    until(lambda: not recreation.monitor(session, primary), session.hypr)
    receipt["output_disappearance_mono_ns"] = time.monotonic_ns()
    mode = f'{old_monitor["width"]}x{old_monitor["height"]}@{old_monitor["refreshRate"]:.3f}'
    position = f'{old_monitor["x"]}x{old_monitor["y"]}'
    session.hc("eval", f'hl.monitor({{output={json.dumps(primary)},mode={json.dumps(mode)},position={json.dumps(position)},scale={old_monitor["scale"]}}})')
    receipt["creation_request_mono_ns"] = time.monotonic_ns()
    if session.hc("output", "create", "wayland", primary) != "ok":
        raise RuntimeError("primary output recreation failed")
    session.hc("eval", f'hl.monitor({{output={json.dumps(primary)},mode={json.dumps(mode)},position={json.dumps(position)},scale={old_monitor["scale"]}}})')
    receipt["recreated_monitor"] = until(lambda: recreation.monitor(session, primary), session.hypr)
    receipt["recreated_mono_ns"] = time.monotonic_ns()
    session.hc("dispatch", f'hl.dsp.focus({{monitor={json.dumps(primary)}}})')

def opened_render_nodes(processes):
    process_groups = {process.pid for process in processes}
    results = []
    for stat_path in Path("/proc").glob("[0-9]*/stat"):
        try:
            raw = stat_path.read_text()
            rest = raw.rsplit(")", 1)[1].split()
            if len(rest) < 3 or int(rest[2]) not in process_groups:
                continue
            pid = int(stat_path.parent.name)
            devices = sorted({os.readlink(fd) for fd in (Path("/proc") / str(pid) / "fd").glob("*")
                              if os.readlink(fd).startswith("/dev/dri/")})
            results.append({"pid": pid, "process_group": int(rest[2]), "drm_devices": devices,
                            "render_nodes": [device for device in devices if "/renderD" in device]})
        except (OSError, ValueError, IndexError):
            continue
    return results


def verify_gpu_selection(session):
    card_link = Path("/dev/dri/by-path/pci-0000:04:00.0-card")
    render_link = Path("/dev/dri/by-path/pci-0000:04:00.0-render")
    if card_link.resolve(strict=True) != Path(TARGET_GPU["card"]):
        raise RuntimeError(("RTX 2070 SUPER card path changed", str(card_link.resolve())))
    if render_link.resolve(strict=True) != Path(TARGET_GPU["render_node"]):
        raise RuntimeError(("RTX 2070 SUPER render-node path changed", str(render_link.resolve())))
    log = session.instance_log.read_text(errors="replace")
    renderer = next((line for line in log.splitlines()
                     if "Renderer:" in line and TARGET_GPU["name"] in line), None)
    node = next((line for line in log.splitlines()
                 if f"Got node {TARGET_GPU['render_node']}" in line), None)
    devices = read_gpu()["devices"]
    selected = next((device for device in devices if device["index"] == TARGET_GPU["index"]), None)
    if not renderer or not node or not selected or selected["uuid"] != TARGET_GPU["uuid"]:
        raise RuntimeError(("private compositor GPU provenance did not verify",
                            {"renderer_log": renderer, "render_node_log": node,
                             "nvidia_smi_device": selected}))
    opened = opened_render_nodes(session.processes)
    render_nodes = sorted({node_path for process in opened for node_path in process["render_nodes"]})
    if TARGET_GPU["render_node"] not in render_nodes:
        raise RuntimeError(("target render node not open in private process groups",
                            {"expected": TARGET_GPU["render_node"], "observed": render_nodes,
                             "processes": opened}))
    other_render_nodes = [node_path for node_path in render_nodes if node_path != TARGET_GPU["render_node"]]
    return {"requested_device": TARGET_GPU, "selection_environment": {
                "KWIN_DRM_DEVICES": session.env.get("KWIN_DRM_DEVICES"),
                "AQ_DRM_DEVICES": None,
                "AQ_DRM_DEVICES_note": "Not used for this nested AQ_BACKEND_WAYLAND compositor; the parent KWin DRM node is inherited."},
            "renderer_log": renderer, "render_node_log": node,
            "nvidia_smi_device": selected, "private_process_group_drm_fds": opened,
            "observed_private_render_nodes": render_nodes,
            "only_target_render_node_opened": not other_render_nodes,
            "other_render_nodes_opened": other_render_nodes,
            "render_node_open_exclusivity": "not verified when other nodes are open; renderer and Got-node logs identify the active target"}


def active_cycle(session, sampler, backend, label, duration, manifest, folder,
                 record_video=False):
    folder.mkdir(parents=True, exist_ok=False)
    sampler.set_context(backend, "active-setup", label)
    primary = session.output
    configure_backend(session, backend, duration, manifest)
    old_monitor = recreation.monitor(session, primary)
    control_path = folder / "before-effect.png"
    control = recreation.capture(session, primary, control_path)
    lifecycle_log = session.instance_log if backend == "native" else session.out / "hyprland.log"
    compositor_log = session.out / "hyprland.log"
    lifecycle_offset = lifecycle_log.stat().st_size
    draw_offset = compositor_log.stat().st_size
    try:
        client_ids = active_cycle._ids
    except AttributeError:
        active_cycle._ids = iter(range(10, 10000, 2))
        client_ids = active_cycle._ids
    ident = next(client_ids)
    fresh_ident = ident + 1
    video_info = {}
    before_recorder = None
    before_video = folder / "active-through-output-recreation.mkv"
    if record_video:
        video_info["capture_strategy"] = "Start before the effect; keep a segment through output removal/recreation when possible; finalize it after re-add and restart on the recreated output for a dedicated fresh-effect clip. Segments and any inter-frame gaps are measured separately."
        video_info["initial_segment"] = before_video.name
        try:
            before_recorder = recorder_start(session, before_video,
                                             folder / "before-recorder.log")
        except Exception as exc:
            video_info["initial_recorder_error"] = str(exc)
    session.send("open", ident, width=800, height=550, construction="installation")
    client = until(lambda: session.lookup(ident), session.scene)
    protection = session.hc("getprop", "address:" + client["address"], "no_screen_share")
    if protection != "false":
        raise RuntimeError(("unexpected effective capture protection", protection, ident))

    def opened_event():
        events = lifecycle_events(read_since(lifecycle_log, lifecycle_offset), backend)
        return next((event for event in events if event["event"] == "open"), None)

    opened = until(opened_event, session.hypr)
    seed = opened["seed"]
    opened_ns = opened["mono_ns"]
    def source_draws():
        return draw_receipts(read_since(compositor_log, draw_offset), backend, seed, primary,
                             opened_ns)
    source_pre_draws = until(source_draws, session.hypr)
    sampler.set_context(backend, "active-output-removal", label)
    frame_sampler = recreation.OutputFrameSampler(session, primary, folder / "output-samples")
    frame_sampler.start()
    receipt = {"label": label, "backend": backend, "source_seed": seed,
               "source_open_mono_ns": opened_ns, "source_opened_client": ident,
               "source_pre_removal_draw_receipts": source_pre_draws,
               "source_no_screen_share": protection,
               "source_output_generation": source_pre_draws[-1]["output_generation"],
               "old_monitor": old_monitor}
    recreate_output(session, primary, old_monitor, receipt)
    # End the old specimen cleanly, then create a fresh one on the new output.
    if session.lookup(ident):
        session.send("close", ident)
        until(lambda: not session.lookup(ident), session.scene)
    time.sleep(0.15)
    fresh_control_path = folder / "recreated-before-fresh-effect.png"
    fresh_control = recreation.capture(session, primary, fresh_control_path)
    fresh_lifecycle_offset = lifecycle_log.stat().st_size
    fresh_draw_offset = compositor_log.stat().st_size
    after_recorder = None
    recording_path = None
    if record_video:
        video_info["pre_fresh_effect_recorder_alive_after_recreation"] = bool(
            before_recorder is not None and before_recorder.poll() is None)
        if before_recorder is not None:
            try:
                video_info["pre_fresh_effect_segment_stream"] = recorder_stop(before_recorder, before_video)
            except Exception as exc:
                video_info["pre_fresh_effect_segment_error"] = str(exc)
        recording_path = folder / "recreated-fresh-effect.mkv"
        try:
            after_recorder = recorder_start(session, recording_path,
                                            folder / "after-recorder.log")
            video_info["post_recreation_segment"] = recording_path.name
        except Exception as exc:
            video_info["post_recreation_recorder_error"] = str(exc)
    session.send("open", fresh_ident, width=800, height=550,
                 construction="installation")
    fresh_client = until(lambda: session.lookup(fresh_ident), session.scene)
    fresh_protection = session.hc("getprop", "address:" + fresh_client["address"], "no_screen_share")
    if fresh_protection != "false":
        raise RuntimeError(("unexpected fresh effect capture protection", fresh_protection, fresh_ident))

    def fresh_open_event():
        events = lifecycle_events(read_since(lifecycle_log, fresh_lifecycle_offset), backend)
        return next((event for event in events if event["event"] == "open"), None)

    fresh_open = until(fresh_open_event, session.hypr)
    fresh_seed = fresh_open["seed"]
    fresh_receipt = until(
        lambda: draw_receipts(read_since(compositor_log, fresh_draw_offset), backend,
                              fresh_seed, primary, receipt["recreated_mono_ns"]),
        session.hypr,
    )
    effect_path = folder / "recreated-fresh-effect.png"
    effect_image = recreation.capture(session, primary, effect_path)
    visual_difference = ImageChops.difference(fresh_control, effect_image).getbbox()
    if after_recorder:
        time.sleep(min(0.50, duration * 0.40))
        try:
            video_info["recorded_segment_stream"] = recorder_stop(after_recorder, recording_path)
        except Exception as exc:
            video_info["recorded_segment_error"] = str(exc)
    session.send("close", fresh_ident)
    until(lambda: not session.lookup(fresh_ident), session.scene)
    close_ns = time.monotonic_ns()
    time.sleep(max(0.45, duration + 0.2))
    settled_path = folder / "settled.png"
    settled = recreation.capture(session, primary, settled_path)
    idle_difference = ImageChops.difference(fresh_control, settled).getbbox()
    frame_data = frame_sampler.stop()
    save(folder / "output-frame-samples.json", frame_data)
    source_events = lifecycle_events(read_since(lifecycle_log, lifecycle_offset), backend, seed)
    fresh_events = lifecycle_events(read_since(lifecycle_log, fresh_lifecycle_offset), backend, fresh_seed)
    source_ends = [event for event in source_events if event["event"] == "end"]
    fresh_ends = [event for event in fresh_events if event["event"] == "end"]
    source_draws_all = draw_receipts(read_since(compositor_log, draw_offset), backend, seed,
                                    primary, opened_ns)
    source_stale_draws = [draw for draw in source_draws_all if source_ends
                          and draw["mono_ns"] > max(event["mono_ns"] for event in source_ends)]
    fresh_draws_all = draw_receipts(read_since(compositor_log, fresh_draw_offset), backend,
                                    fresh_seed, primary, fresh_open["mono_ns"])
    fresh_stale_draws = [draw for draw in fresh_draws_all if fresh_ends
                         and draw["mono_ns"] > max(event["mono_ns"] for event in fresh_ends)]
    last_pre_draw_ns = source_pre_draws[-1]["mono_ns"]
    source_age_ms = (receipt["remove_request_mono_ns"] - last_pre_draw_ns) / 1_000_000
    fresh_receipts = draw_receipts(read_since(compositor_log, fresh_draw_offset), backend,
                                   fresh_seed, primary, receipt["recreated_mono_ns"])
    receipt.update({
        "source_lifecycle_events": source_events,
        "source_lifecycle_end_before_remove": any(event["mono_ns"] <= receipt["remove_request_mono_ns"] for event in source_ends),
        "source_draw_age_at_remove_request_ms": source_age_ms,
        "source_active_at_remove_request": bool(source_events and source_events[0]["event"] == "open"
                                                  and 0 <= source_age_ms <= 100
                                                  and not any(event["mono_ns"] <= receipt["remove_request_mono_ns"] for event in source_ends)),
        "fresh_effect_seed": fresh_seed,
        "fresh_effect_open_mono_ns": fresh_open["mono_ns"],
        "fresh_effect_opened_client": fresh_ident,
        "fresh_effect_no_screen_share": fresh_protection,
        "fresh_effect_draw_receipts_after_recreation": fresh_receipts,
        "fresh_effect_draw_observed_after_recreation": bool(fresh_receipts),
        "fresh_effect_output_generation": fresh_receipts[0]["output_generation"] if fresh_receipts else None,
        "fresh_effect_generation_differs_from_pre_removal": bool(fresh_receipts and
            fresh_receipts[0]["output_generation"] != receipt["source_output_generation"]),
        "fresh_effect_visual_difference_bbox_vs_recreated_idle": visual_difference,
        "fresh_effect_lifecycle_events": fresh_events,
        "fresh_effect_end_observed": bool(fresh_ends),
        "fresh_effect_close_mono_ns": close_ns,
        "source_lifecycle_termination_observed": bool(source_ends),
        "source_stale_draws_after_end": source_stale_draws,
        "fresh_stale_draws_after_end": fresh_stale_draws,
        "stale_draw_check_status": ("stale-draw-observed" if source_stale_draws or fresh_stale_draws
                                    else "no-post-end-receipts" if source_ends and fresh_ends
                                    else "unverified-no-lifecycle-end"),
        "settled_difference_bbox_vs_recreated_idle": idle_difference,
        "captures": [p.name for p in (control_path, fresh_control_path, effect_path, settled_path)],
        "output_sampler": {"continuous_video_captured": False,
                           "target_interval_ms": frame_data["target_interval_ms"],
                           "successful_frames": len(frame_data["frames"]),
                           "capture_failures": frame_data["capture_failures"],
                           "max_successful_frame_start_gap_ms": frame_data["max_successful_frame_start_gap_ms"]},
        "video": video_info,
        "recorded_video_is_human_review_material_only": True,
        "verdict": "unverified",
    })
    return receipt


def idle_cycle(session, sampler, backend, label, folder):
    folder.mkdir(parents=True, exist_ok=False)
    try:
        disabled_readback = set_idle(session)
    except Exception as exc:
        disabled_readback = {"verified": False, "error": str(exc)}
    primary = session.output
    old_monitor = recreation.monitor(session, primary)
    before = recreation.capture(session, primary, folder / "before-idle-recreation.png")
    log = session.out / "hyprland.log"
    draw_offset = log.stat().st_size
    receipt = {"label": label, "backend": backend, "phase": "idle-control",
               "old_monitor": old_monitor, "effect_disabled_readback": disabled_readback}
    sampler.checkpoint("idle-control-before", backend, label)
    recreate_output(session, primary, old_monitor, receipt)
    time.sleep(0.25)
    after = recreation.capture(session, primary, folder / "after-idle-recreation.png")
    receipt["idle_image_difference_bbox"] = ImageChops.difference(before, after).getbbox()
    text = read_since(log, draw_offset)
    receipt["construction_draw_receipts_during_idle"] = [
        {"seed": int(match[1]), "backend": match[2], "mono_ns": int(match[3]),
         "monitor": match[4], "output_generation": int(match[5])}
        for match in recreation.DRAW.finditer(text) if match[4] == primary
    ]
    invalid_reasons = []
    if not disabled_readback.get("verified"):
        invalid_reasons.append("window effect disabled-option readback did not verify")
    if receipt["construction_draw_receipts_during_idle"]:
        invalid_reasons.append("Construction draw receipts occurred during idle control")
    receipt["control_valid"] = not invalid_reasons
    receipt["control_invalid_reasons"] = invalid_reasons
    sampler.checkpoint("idle-control-after", backend, label)
    save(folder / "cycle.json", receipt)
    return receipt


def resource_receipts(session, cycles):
    logs = []
    for path in (session.out / "hyprland.log", session.out / "private-hyprland.log"):
        if path.is_file():
            logs.append(path.read_text(errors="replace"))
    text = "\n".join(logs)
    owners = [
        {"backend": match[1], "scope": match[2], "event": match[3],
         "seed": int(match[4]), "owner": int(match[5]), "live_owners": int(match[6]),
         "resource_count": int(match[7]), "mono_ns": int(match[8])}
        for match in recreation.OWNER.finditer(text)
    ]
    gpu_lines = [line for line in text.splitlines() if recreation.GPU_RESOURCE.search(line)]
    result = []
    for cycle in cycles:
        if cycle.get("phase") == "idle-control":
            continue
        seeds = {cycle.get("source_seed"), cycle.get("fresh_effect_seed")}
        seeds.discard(None)
        scoped_gpu = [line for line in gpu_lines
                      if (m := recreation.GPU_RESOURCE.search(line))
                      and m["backend"] == cycle["backend"] and int(m["seed"]) in seeds]
        scoped_owners = [record for record in owners
                         if record["backend"] == cycle["backend"] and record["seed"] in seeds]
        owner_balance = None
        if cycle["backend"] == "package":
            events = [r for r in scoped_owners if r["scope"] == "animation"]
            acquired, released = {}, {}
            for row in events:
                target = acquired if row["event"] == "acquire" else released if row["event"] == "release" else None
                if target is not None:
                    target[row["owner"]] = target.get(row["owner"], 0) + 1
            owner_balance = {"acquired": acquired, "released": released,
                             "balanced": bool(acquired and acquired == released)}
        unpaired_allocations = []
        grouped = recreation.group_gpu_resource_records(scoped_gpu)
        for group in grouped:
            events = group["events"]
            if "allocate" in events and not any(event in ("delete-request", "delete-unavailable")
                                                  for event in events):
                unpaired_allocations.append({"scope": group["scope"], "seed": group["seed"],
                                             "allocation_id": group["allocation_id"],
                                             "events": events})
        result.append({"label": cycle["label"], "backend": cycle["backend"],
                       "source_seed": cycle.get("source_seed"),
                       "fresh_effect_seed": cycle.get("fresh_effect_seed"),
                       "ownership_records_for_target_seeds": scoped_owners,
                       "package_animation_owner_balance": owner_balance,
                       "gpu_resource_records_for_target_seeds": scoped_gpu,
                       "gpu_resource_events_by_allocation": grouped,
                       "allocations_without_delete_receipt": unpaired_allocations,
                       "delete_unavailable_count": sum("delete-unavailable" in g["events"] for g in grouped),
                       "scope_note": "GL delete-request is not driver reclamation; incomplete diagnostics and borrowed/pool resources are excluded."})
    global_records = [line for line in gpu_lines
                      if (m := recreation.GPU_RESOURCE.search(line)) and int(m["seed"]) == 0]
    global_owner_records = [record for record in owners if record["seed"] == 0]
    return {"per_cycle": result, "backend_global_seed_zero_gpu_resource_records": global_records,
            "backend_global_seed_zero_owner_records": global_owner_records,
            "all_owner_records": owners,
            "limits": ["Instrumentation accounts only Construction-owned logged C++ objects.",
                       "delete-request does not prove driver completion, VRAM release, or absence from pools.",
                       "Borrowed compositor pools, package shared-program/Instance paths, GL helper internals, and physical residency are outside coverage."]}

def memory_trend_summary(samples):
    summary = {}
    for backend in ("native", "package"):
        phases = {}
        for phase in ("matched-idle-before-active", "matched-idle-after-active"):
            points = []
            for sample in samples:
                if sample.get("kind") != "matched-checkpoint" or sample.get("backend") != backend or sample.get("phase") != phase:
                    continue
                memory = sample.get("process_memory", {})
                devices = sample.get("nvidia", {}).get("devices", [])
                target = next((device for device in devices if device.get("index") == TARGET_GPU["index"]), None)
                gpu_memory = target.get("memory_used_mib") if target else None
                points.append({"cycle": sample.get("cycle"), "mono_ns": sample.get("mono_ns"),
                               "rss_kib": memory.get("rss_kib"), "pss_kib": memory.get("pss_kib"),
                               "target_gpu_memory_used_mib": gpu_memory})
            points.sort(key=lambda point: point["mono_ns"] or 0)
            metrics = {}
            for key in ("rss_kib", "pss_kib", "target_gpu_memory_used_mib"):
                values = [float(point[key]) for point in points
                          if point.get(key) not in (None, "N/A", "[N/A]")]
                metrics[key] = {"count": len(values), "first": values[0] if values else None,
                                "last": values[-1] if values else None,
                                "delta": values[-1] - values[0] if len(values) > 1 else None,
                                "minimum": min(values) if values else None,
                                "maximum": max(values) if values else None}
            phases[phase] = {"points": points, "metrics": metrics}
        summary[backend] = phases
    return {"matched_idle_checkpoints": summary,
            "note": "Endpoint/range summaries of matched idle checkpoints; device-global GPU memory includes unrelated workloads and is not process-attributed."}


def leak_verdict(receipts):
    """Scoped leak verdict naming exactly what was counted and what was not."""
    per_cycle = receipts["per_cycle"]
    grouped = recreation.group_gpu_resource_records(
        receipts["backend_global_seed_zero_gpu_resource_records"])
    result = {}
    for backend in ("native", "package"):
        rows = [row for row in per_cycle if row["backend"] == backend]
        gl = {"intercepted_allocations": 0, "allocations_with_delete_request": 0,
              "allocations_without_delete_receipt": 0, "coverage_gap_records": 0}
        for group in grouped:
            if group["backend"] != backend:
                continue
            events = group["events"]
            if "allocate" in events:
                gl["intercepted_allocations"] += 1
                if any(event in ("delete-request", "delete-unavailable") for event in events):
                    gl["allocations_with_delete_request"] += 1
                else:
                    gl["allocations_without_delete_receipt"] += 1
            gl["coverage_gap_records"] += events.count("coverage-gap")
        for row in rows:
            for group in row["gpu_resource_events_by_allocation"]:
                gl["coverage_gap_records"] += group["events"].count("coverage-gap")
        cpp = {"measured_and_warmup_cycles": len(rows)}
        if backend == "package":
            balances = [row["package_animation_owner_balance"] for row in rows
                        if row.get("package_animation_owner_balance")]
            cpp["animation_owner_balanced_cycles"] = sum(bool(b["balanced"]) for b in balances)
            cpp["animation_owner_balance_cycles_observed"] = len(balances)
        else:
            finals = sorted((row for row in receipts["backend_global_seed_zero_owner_records"]
                             if row["backend"] == backend), key=lambda row: row["mono_ns"])
            last = finals[-1] if finals else None
            cpp["final_seed_zero_snapshot"] = ({"live_owners": last["live_owners"],
                                                "resource_count": last["resource_count"]}
                                               if last else None)
        result[backend] = {"cpp_owner_counters": cpp, "gl_names_bytes": gl}
    missing = ["Package shared-program/Instance GL allocations are not intercepted "
               "(coverage-gap receipts only): outstanding package GL names/bytes cannot be counted.",
               "Driver reclamation, borrowed compositor pools and physical residency are not measured; "
               "a delete-request receipt is not reclamation."]
    return {"scope": "Tracked C++ owner counters and intercepted GL allocation/delete-request "
                      "receipts only; borrowed pools, GL helper internals and driver state excluded.",
            "backends": result, "missing_measurements": missing,
            "verdict": "unverified: C++ owner counters above are the measured scope; "
                       "GL names/bytes for the package are unmeasured (see missing_measurements)"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--plugin", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--expected-package-digest", required=True)
    parser.add_argument("--cycles-per-backend", type=int, default=10)
    parser.add_argument("--idle-controls-per-backend", type=int, default=5)
    parser.add_argument("--duration", type=float, default=1.25)
    args = parser.parse_args()
    if args.cycles_per_backend < 10:
        parser.error("--cycles-per-backend must be at least 10 measured active cycles")
    if args.idle_controls_per_backend < 1:
        parser.error("--idle-controls-per-backend must be positive")
    if args.duration < 0.8:
        parser.error("--duration must be at least 0.8 seconds for a reviewable fresh effect")
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True)
    expected_digest = args.expected_package_digest.lower()
    if not re.fullmatch(r"[0-9a-f]{64}", expected_digest):
        parser.error("--expected-package-digest must be 64 hexadecimal characters")
    observed_digest, package_files = recreation.package_identity_digest(manifest)
    if observed_digest != expected_digest:
        parser.error(f"package digest mismatch: expected {expected_digest}, observed {observed_digest}")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    (out / "cycles").mkdir()
    run = {"status": "not-run", "verdict": "unverified", "scope": "private nested NVIDIA Construction output-recreation soak",
           "plugin": str(plugin), "plugin_sha256": sha256(plugin),
           "manifest": str(manifest), "package_digest": observed_digest,
           "package_files": package_files,
           "cycles_per_backend": args.cycles_per_backend,
           "idle_controls_per_backend": args.idle_controls_per_backend,
           "duration_seconds": args.duration,
           "same_private_compositor_required": True,
           "requested_gpu": TARGET_GPU,
           "human_review": "pending; recordings and stills are evidence only, no visual pass claimed",
           "unverified": ["Device-global NVIDIA memory/utilization includes unrelated workloads.",
                          "Bounded trend cannot prove absolute leak freedom or physical VRAM reclamation.",
                          "Output generation is a monitor-object pointer, not an authoritative lifecycle epoch."]}
    save(out / "run.json", run)
    all_cycles, cleanup = [], {"status": "not-run", "failures": []}
    runtime_path = None
    with tempfile.TemporaryDirectory(prefix="c.", dir="/tmp") as tmp:
        runtime_path = Path(tmp)
        session = evidence.Session(runtime_path, out, plugin,
                                   evidence.recorder_path(os.environ.get("WF_RECORDER")),
                                   capture_boot=True)
        session.env["KWIN_DRM_DEVICES"] = TARGET_GPU["kwin_device_env"]
        session.env["HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE"] = "1"
        session.env["HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS"] = "lifecycle"
        run["diagnostic_environment"] = {"HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE": "1",
                                         "HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS": "lifecycle"}
        sampler = None
        try:
            instance = session.boot()
            run["gpu_selection"] = verify_gpu_selection(session)
            if run["gpu_selection"]["other_render_nodes_opened"]:
                run["unverified"].append("Private processes opened additional render-node FDs; selected active renderer is RTX 2070 SUPER, but other-device exclusivity is not proven.")
            run["private_instance"] = instance
            run["private_compositor_pid"] = session.hypr_pid
            run["system_info"] = sp.run(["Hyprland", "--version"], text=True,
                                         capture_output=True, timeout=8).stdout.strip()
            run["nvidia_baseline"] = read_gpu()
            ensure_secondary(session)
            sampler = ProcessAndGpuSampler(session.hypr_pid)
            sampler.start()
            sampler.checkpoint("warmup-start", None)
            for backend in ("native", "package"):
                # Each backend gets an unmeasured warmup in the same compositor.
                warmup_label = f"{backend}-warmup"
                sampler.checkpoint("warmup-before", backend, warmup_label)
                warmup = active_cycle(session, sampler, backend, warmup_label, args.duration,
                                      manifest, out / "cycles" / warmup_label,
                                      record_video=False)
                warmup["phase"] = "warmup"
                all_cycles.append(warmup)
                save(out / "cycles.json", all_cycles)
                sampler.checkpoint("warmup-idle-after", backend, warmup_label)
                for measured in range(1, args.cycles_per_backend + 1):
                    label = f"{backend}-measured-{measured:02d}"
                    sampler.checkpoint("matched-idle-before-active", backend, label)
                    item = active_cycle(session, sampler, backend, label, args.duration,
                                        manifest, out / "cycles" / label,
                                        record_video=True)
                    item["phase"] = "measured-active"
                    item["measured_index"] = measured
                    all_cycles.append(item)
                    save(out / "cycles.json", all_cycles)
                    sampler.checkpoint("matched-idle-after-active", backend, label)
                    if measured % max(1, args.cycles_per_backend // args.idle_controls_per_backend) == 0:
                        idle_num = sum(1 for row in all_cycles if row.get("backend") == backend
                                       and row.get("phase") == "idle-control") + 1
                        if idle_num <= args.idle_controls_per_backend:
                            idle_label = f"{backend}-idle-control-{idle_num:02d}"
                            sampler.checkpoint("matched-idle-before-control", backend, idle_label)
                            idle = idle_cycle(session, sampler, backend, idle_label,
                                              out / "cycles" / idle_label)
                            all_cycles.append(idle)
                            save(out / "cycles.json", all_cycles)
                # Ensure each backend's configuration is off during its final matched idle period.
                set_idle(session)
                sampler.checkpoint("backend-idle-final", backend)
                time.sleep(0.4)
            remaining_clients = [client for client in json.loads(session.hc("-j", "clients"))
                                 if client.get("pid") == session.scene.pid
                                 and client.get("title", "").startswith("PaperEvidence-")]
            if remaining_clients:
                raise RuntimeError(("active specimen clients remain before plugin unload", remaining_clients))
            sampler.checkpoint("before-plugin-unload", None)
            unload_offsets = {"process_log": (out / "hyprland.log").stat().st_size,
                              "private_log": session.instance_log.stat().st_size}
            run["plugin_unload_request_mono_ns"] = time.monotonic_ns()
            try:
                session.hc("plugin", "unload", str(plugin))
                run["plugin_unload"] = "ok"
            except Exception as exc:
                run["plugin_unload"] = {"error": str(exc)}
                cleanup["failures"].append("plugin unload failed: " + str(exc))
            time.sleep(0.35)
            sampler.checkpoint("after-plugin-unload", None)
            if run.get("plugin_unload") == "ok":
                unload_text = (read_since(out / "hyprland.log", unload_offsets["process_log"]) +
                               read_since(session.instance_log, unload_offsets["private_log"]))
                run["plugin_unload_cleanup_diagnostics"] = [line for line in unload_text.splitlines()
                    if "gpu-resource" in line or "ownership backend=" in line]
                run["plugin_unload_log_scope"] = "lines appended after the recorded pre-unload offsets; only gpu-resource/ownership records"
            cleanup["status"] = "session-cleanup-pending"
        except Exception as exc:
            run["status"] = "unavailable"
            run["error"] = str(exc)
            cleanup["execution_error"] = str(exc)
        finally:
            frame_sampler = getattr(session, "_construction_output_sampler", None)
            if frame_sampler is not None:
                try:
                    frame_data = frame_sampler.stop()
                    save(frame_sampler.folder.parent / "output-frame-samples.json", frame_data)
                except Exception as exc:
                    cleanup["failures"].append("output frame sampler cleanup failed: " + str(exc))
            if sampler is not None:
                sampler.stop()
                save(out / "memory-samples.json", {
                    "measurement": "private compositor /proc smaps_rollup RSS/PSS and device-global NVIDIA nvidia-smi; compute-app process memory when exposed",
                    "compositor_pid": session.hypr_pid,
                    "samples": sampler.samples,
                    "limits": ["RSS/PSS are host mappings, not GPU allocations.",
                               "NVIDIA device metrics are global and affected by unrelated processes.",
                               "Graphics contexts may not appear in nvidia-smi compute-app accounting."]})
            process_rows = []
            for process in session.processes:
                process_rows.append({"pid": process.pid, "returncode_before_cleanup": process.poll()})
            try:
                session.cleanup()
            except Exception as exc:
                cleanup["failures"].append("session cleanup raised: " + str(exc))
            cleanup["processes"] = [{"pid": process.pid, "returncode_after_cleanup": process.poll()}
                                    for process in session.processes]
            cleanup["pre_cleanup_processes"] = process_rows
            cleanup["private_runtime_existed_during_cleanup"] = runtime_path.exists()
            lingering = [row for row in cleanup["processes"] if row["returncode_after_cleanup"] is None]
            if lingering:
                cleanup["failures"].append("processes still alive after cleanup: " + str([row["pid"] for row in lingering]))
            cleanup["status"] = "failed" if cleanup["failures"] else "completed"
            save(out / "cleanup.json", cleanup)
            if (out / "hyprland.log").is_file():
                shutil.copyfile(out / "hyprland.log", out / "hyprland-process.log")
    cleanup["private_runtime_removed_after_context"] = not runtime_path.exists()
    if cleanup["private_runtime_removed_after_context"] is not True:
        cleanup["failures"].append("temporary runtime directory remained after context exit")
        cleanup["status"] = "failed"
    save(out / "cleanup.json", cleanup)
    if (out / "hyprland.log").is_file():
        shutil.copyfile(out / "hyprland.log", out / "hyprland-process.log")
    log = "\n".join(p.read_text(errors="replace") for p in
                     (out / "hyprland.log", out / "private-hyprland.log") if p.is_file())
    run["driver_log"] = [line for line in log.splitlines()
                         if re.search(r"\b(Vendor|Renderer|GL version):", line)]
    run["resource_receipts"] = resource_receipts(session, all_cycles)
    run["leak_verdict"] = leak_verdict(run["resource_receipts"])
    run["cycles"] = all_cycles
    run["memory_samples_file"] = "memory-samples.json"
    run["memory_trend_analysis"] = memory_trend_summary(sampler.samples if sampler else [])
    run["cleanup"] = cleanup
    measured_rows = [cycle for cycle in all_cycles if cycle.get("phase") == "measured-active"]
    run["observed_active_measured_cycles"] = {
        backend: sum(cycle.get("backend") == backend for cycle in measured_rows)
        for backend in ("native", "package")}
    valid_idle = [cycle for cycle in all_cycles if cycle.get("phase") == "idle-control"
                  and cycle.get("control_valid")]
    run["observed_idle_controls"] = {
        backend: sum(cycle.get("backend") == backend for cycle in valid_idle)
        for backend in ("native", "package")}
    run["invalid_idle_controls"] = [cycle for cycle in all_cycles
                                    if cycle.get("phase") == "idle-control" and not cycle.get("control_valid")]
    run["cycle_analysis"] = {
        backend: {"measured_cycles": len([cycle for cycle in measured_rows if cycle.get("backend") == backend]),
                  "source_animation_active_at_remove": sum(bool(cycle.get("source_active_at_remove_request"))
                      for cycle in measured_rows if cycle.get("backend") == backend),
                  "fresh_effect_draw_after_recreation": sum(bool(cycle.get("fresh_effect_draw_observed_after_recreation"))
                      for cycle in measured_rows if cycle.get("backend") == backend),
                  "stale_draw_cycles": sum(bool(cycle.get("source_stale_draws_after_end") or cycle.get("fresh_stale_draws_after_end"))
                      for cycle in all_cycles if cycle.get("backend") == backend)}
        for backend in ("native", "package")}
    run["recording_coverage"] = {}
    for backend in ("native", "package"):
        rows = [cycle for cycle in measured_rows if cycle.get("backend") == backend]
        files, segments, errors, alive_after_recreation = [], [], [], 0
        for cycle in rows:
            video = cycle.get("video", {})
            if video.get("capture_strategy"):
                if video.get("pre_fresh_effect_recorder_alive_after_recreation"):
                    alive_after_recreation += 1
                for key in ("initial_segment", "post_recreation_segment"):
                    name = video.get(key)
                    path = out / "cycles" / cycle["label"] / name if name else None
                    if path and path.is_file() and path.stat().st_size:
                        files.append(str(path.relative_to(out)))
                for metadata_key, name_key in (("pre_fresh_effect_segment_stream", "initial_segment"),
                                               ("recorded_segment_stream", "post_recreation_segment")):
                    metadata = video.get(metadata_key)
                    if metadata and metadata.get("recorded_frames", 0) > 0:
                        name = video.get(name_key) or video.get("initial_segment")
                        segments.append({"cycle": cycle["label"], "path": str((out / "cycles" / cycle["label"] / name).relative_to(out)),
                                         "frames": metadata["recorded_frames"], "width": metadata.get("width"),
                                         "height": metadata.get("height"), "max_gap_ms": metadata.get("max_recorded_timestamp_gap_ms"),
                                         "exit_code": metadata.get("recorder_exit_code")})
                for key, value in video.items():
                    if key.endswith("_error"):
                        errors.append({"cycle": cycle["label"], "stage": key, "error": value})
        run["recording_coverage"][backend] = {
            "measured_cycles": len(rows),
            "recorder_attempts": sum(bool(cycle.get("video", {}).get("capture_strategy")) for cycle in rows),
            "pre_fresh_effect_recorder_alive_after_recreation": alive_after_recreation,
            "recorded_segment_files": files, "validated_segments": segments,
            "recording_errors": errors,
            "idle_controls_and_warmups_recorded": False}
    run["cleanup_findings"] = []
    for cycle in all_cycles:
        if cycle.get("phase") not in ("warmup", "measured-active"):
            continue
        if not cycle.get("source_active_at_remove_request"):
            run["cleanup_findings"].append({"cycle": cycle["label"], "finding": "source activity at removal not verified"})
        if not cycle.get("fresh_effect_draw_observed_after_recreation"):
            run["cleanup_findings"].append({"cycle": cycle["label"], "finding": "fresh post-recreation effect draw not observed"})
        if cycle.get("source_stale_draws_after_end") or cycle.get("fresh_stale_draws_after_end"):
            run["cleanup_findings"].append({"cycle": cycle["label"], "finding": "draw receipt after lifecycle end observed"})
    for resource in run["resource_receipts"]["per_cycle"]:
        if resource.get("package_animation_owner_balance") and not resource["package_animation_owner_balance"]["balanced"]:
            run["cleanup_findings"].append({"cycle": resource["label"], "finding": "package animation-owner imbalance"})
        if resource.get("delete_unavailable_count") or resource.get("allocations_without_delete_receipt"):
            run["cleanup_findings"].append({"cycle": resource["label"], "finding": "tracked GL delete/unpaired-allocation cleanup needs inspection",
                                            "delete_unavailable_count": resource.get("delete_unavailable_count"),
                                            "allocations_without_delete_receipt": resource.get("allocations_without_delete_receipt")})
    try:
        run["post_run_package_digest"] = recreation.package_identity_digest(manifest)[0]
        run["package_unchanged_during_run"] = run["post_run_package_digest"] == observed_digest
    except Exception as exc:
        run["post_run_package_digest_error"] = str(exc)
        run["package_unchanged_during_run"] = False
    if run.get("status") == "unavailable":
        if cleanup["failures"]:
            run["status"] = "unavailable-with-cleanup-failures"
    else:
        run["status"] = "observed" if cleanup["status"] == "completed" else "observed-with-cleanup-failures"
    run["verdict"] = "unverified"
    save(out / "run.json", run)
    memory_notes = []
    for backend in ("native", "package"):
        metrics = run["memory_trend_analysis"]["matched_idle_checkpoints"][backend]["matched-idle-after-active"]["metrics"]
        rss, pss, gpu = metrics["rss_kib"], metrics["pss_kib"], metrics["target_gpu_memory_used_mib"]
        memory_notes.append(f"{backend}: RSS {rss['first']} -> {rss['last']} KiB; PSS {pss['first']} -> {pss['last']} KiB; RTX 2070 SUPER device memory {gpu['first']} -> {gpu['last']} MiB.")
    report = [
        "# Construction output-recreation soak - human review pending",
        "",
        f"Evidence: {out}",
        f"Plugin SHA-256: {run['plugin_sha256']}",
        f"Package bundle SHA-256: {observed_digest} (caller-supplied identity; trusted origin not established)",
        f"Private compositor PID: {run.get('private_compositor_pid')}; GPU: {TARGET_GPU['name']} on {TARGET_GPU['render_node']}.",
        f"Private process-group render-node FDs: {run.get('gpu_selection', {}).get('observed_private_render_nodes')}; other opened nodes: {run.get('gpu_selection', {}).get('other_render_nodes_opened')}.",
        f"Run status: {run['status']}; execution error if present: {run.get('error')}.",
        f"Measured active cycles: {run['observed_active_measured_cycles']}; valid idle controls: {run['observed_idle_controls']}; invalid controls: {len(run['invalid_idle_controls'])}.",
        f"Active-at-removal and fresh-effect receipts: {run['cycle_analysis']}.",
        "",
        "## Review material",
        f"wf-recorder attempts/validated segments: { {backend: (run['recording_coverage'][backend]['recorder_attempts'], len(run['recording_coverage'][backend]['validated_segments']), run['recording_coverage'][backend]['pre_fresh_effect_recorder_alive_after_recreation']) for backend in ('native', 'package')} }. Each measured cycle has a pre/fresh-effect clip attempt; segments are split after output recreation, with any frame gaps in run.json.",
        "Per-cycle full-output PNG sampling is discrete, not continuous video; video timing is not presentation telemetry.",
        "These artifacts are for human review; no visual review is claimed or passed.",
        "",
        "## Bounded memory analysis",
        *memory_notes,
        "RSS/PSS are process host mappings; NVIDIA device memory/utilization is device-global and includes unrelated workloads.",
        "",
        "## Cleanup and limitations",
        f"Private teardown: {cleanup['status']}; failures: {cleanup['failures']}.",
        f"Tracked owner/GL cleanup findings: {len(run['cleanup_findings'])}; detailed receipts are in run.json.",
        "Logged GL delete requests do not prove physical driver reclamation; counters omit borrowed pools, package shared paths, GL helper internals, and physical residency.",
        f"Scoped leak verdict: {run['leak_verdict']['verdict']}",
        f"Missing measurements: {run['leak_verdict']['missing_measurements']}",
        "Output-generation values are monitor-object pointers, not authoritative lifecycle epochs.",
    ]
    (out / "review.md").write_text("\n".join(report) + "\n")
    print(out / "run.json")
    if cleanup["failures"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
