#!/usr/bin/env python3
"""Exercise live Construction privacy, session-lock, and overlap behavior.

Runs native Construction and the installed Construction package in disposable
KWin -> Hyprland sessions. It never connects to the host display or IPC. The
recorded receipts and captures are bounded evidence, not presentation telemetry
or a human visual-review verdict.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile
import time

import numpy as np
from PIL import Image

import construction_evidence as evidence
import construction_output_recreation_evidence as recreation
import construction_output_recreation_soak as soak


SIZE = (480, 320)
DURATION = 12.0


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def wait_for(predicate, process, detail, timeout=10.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError((detail, "private compositor exited", process.returncode))
        value = predicate()
        if value:
            return value
        time.sleep(0.05)
    raise RuntimeError((detail, "timed out"))


def rows_from_log(path):
    if not path.is_file():
        return []
    lines = path.read_text(errors="replace").split("\n")[:-1]
    return [json.loads(line) for line in lines if line.startswith("{")]


def wait_capture_rows(path, process, count, detail, timeout=8.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        rows = rows_from_log(path)
        if len(rows) >= count or process.poll() is not None:
            return rows
        time.sleep(0.05)
    raise RuntimeError((detail, "timed out waiting for capture protocol result", rows_from_log(path)))


def markers(image):
    pixels = np.asarray(image.convert("RGB"))
    return {str(generation): evidence.sentinel(pixels, generation)
            for generation in (0, 1, "edge")}


def marker_count(found):
    return sum(row[4] for row in found.values() if row)


def start_capture(session, client, directory, log):
    process = session.start(log, [str(client), session.output, str(directory)], stdin=sp.PIPE)
    process.stdin.write(b'{"capture":true}\n')
    process.stdin.flush()
    return process


def validate_ready_capture(session, directory, log, process):
    rows = wait_capture_rows(log, process, 2, "initial output capture")
    require(len(rows) >= 2 and rows[1] == {"parked": True},
            ("capture client did not produce and park a real frame", rows,
             log.read_text(errors="replace")))
    require(set(rows[0]) == {"ready", "width", "height", "format"} and
            rows[0]["format"] == "ppm-rgb8",
            ("unexpected capture metadata", rows[0]))
    path = Path(rows[0]["ready"]).resolve(strict=True)
    require(path.parent == directory.resolve(strict=True),
            ("capture escaped evidence directory", path))
    monitor = session.monitor()
    require((rows[0]["width"], rows[0]["height"]) ==
            (monitor["width"], monitor["height"]),
            ("unexpected capture extent", rows[0], monitor))
    with Image.open(path) as image:
        require(image.mode == "RGB" and image.size == (monitor["width"], monitor["height"]),
                ("unexpected capture image", image.mode, image.size))
        result = {"path": str(path), "format": rows[0]["format"],
                  "size": list(image.size), "markers": markers(image)}
    return result


def explicit_capture_denial(process, log):
    text = log.read_text(errors="replace")
    failures = [line for line in text.splitlines()
                if line.startswith("capture-hold-client: capture failed, reason ")]
    stopped = [line for line in text.splitlines()
               if line == "capture-hold-client: capture session stopped or denied"]
    return process.poll() is not None and process.returncode != 0 and len(failures) + len(stopped) == 1, text


def end_capture(process):
    if process.poll() is None:
        try:
            process.stdin.write(b'{"quit":true}\n')
            process.stdin.flush()
            process.wait(timeout=3)
        except (BrokenPipeError, sp.TimeoutExpired):
            evidence.stop(process)


def effect_receipts(session, backend, seed, offset, since_ns=0):
    return soak.draw_receipts(soak.read_since(session.out / "hyprland.log", offset),
                              backend, seed, session.output, since_ns)


def lifecycle_log(session, backend):
    return session.instance_log if backend == "native" else session.out / "hyprland.log"


def open_effect(session, backend, manifest, ident, duration, *, configure=True):
    if configure:
        soak.configure_backend(session, backend, duration, manifest)
    life = lifecycle_log(session, backend)
    compositor = session.out / "hyprland.log"
    life_offset = life.stat().st_size
    draw_offset = compositor.stat().st_size
    session.send("open", ident, width=SIZE[0], height=SIZE[1], construction="installation")
    client = wait_for(lambda: session.lookup(ident), session.hypr, (backend, ident, "mapped"))
    selector = "address:" + client["address"]
    protection = session.hc("getprop", selector, "no_screen_share")
    require(protection == "false", (backend, ident, "public fixture unexpectedly protected", protection))

    def opened():
        events = soak.lifecycle_events(soak.read_since(life, life_offset), backend)
        return next((event for event in events if event["event"] == "open"), None)

    opened_event = wait_for(opened, session.hypr, (backend, ident, "open event"))
    seed = opened_event["seed"]

    def drew():
        return effect_receipts(session, backend, seed, draw_offset, opened_event["mono_ns"])

    first_draws = wait_for(drew, session.hypr, (backend, ident, "real-pass draw"))
    time.sleep(0.15)
    return {"ident": ident, "client": client, "selector": selector, "seed": seed,
            "opened_ns": opened_event["mono_ns"], "life_offset": life_offset,
            "draw_offset": draw_offset, "first_draws": first_draws}


def wait_end(session, backend, effect, detail, timeout=10.0):
    life = lifecycle_log(session, backend)

    def ended():
        events = soak.lifecycle_events(soak.read_since(life, effect["life_offset"]),
                                       backend, effect["seed"])
        event = next((event for event in events if event["event"] == "end"), None)
        if event or backend != "native":
            return event
        # Native Style::end also emits a seed-scoped renderer snapshot after
        # clearing its site, even when no site-specific end log was emitted.
        text = soak.read_since(session.out / "hyprland.log", effect["draw_offset"])
        pattern = (r"\[hyprimate\] construction ownership backend=native "
                   r"scope=shared-cache event=snapshot seed=" + str(effect["seed"]) +
                   r"\s+owner=\d+ live_owners=\d+ resource_count=\d+ mono_ns=(\d+)")
        match = re.search(pattern, text)
        return ({"event": "end", "seed": effect["seed"], "mono_ns": int(match.group(1)),
                 "source": "native-style-retirement-snapshot"} if match else None)

    return wait_for(ended, session.hypr, (backend, detail, "end event"), timeout)


def run_privacy_revocation(session, backend, manifest, capture_client, duration, case_dir):
    case_dir.mkdir()
    effect = open_effect(session, backend, manifest, 40, duration)
    before_path = case_dir / "before-revocation.png"
    def visible_control():
        found = markers(recreation.capture(session, session.output, before_path))
        return found if marker_count(found) > 0 else None

    before_markers = wait_for(visible_control, session.hypr,
                              (backend, "positive source sentinel"), timeout=8)

    capture_dir = case_dir / "pre-revocation-export"
    capture_log = case_dir / "pre-revocation-capture.log"
    capture = start_capture(session, capture_client, capture_dir, capture_log)
    exported = validate_ready_capture(session, capture_dir, capture_log, capture)
    require(marker_count(exported["markers"]) > 0,
            (backend, "positive capture control lacks source sentinel", exported))

    update = ('assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",value="1",window=' +
              json.dumps(effect["selector"]) + '})).ok)')
    session.hc("eval", update)
    protection = session.hc("getprop", effect["selector"], "no_screen_share")
    require(protection == "true", (backend, "privacy revocation did not apply", protection))
    applied_ns = time.monotonic_ns()

    post_request_sent = False
    if capture.poll() is None:
        try:
            capture.stdin.write(b'{"capture":true}\n')
            capture.stdin.flush()
            post_request_sent = True
        except BrokenPipeError:
            pass
    capture_rows = wait_capture_rows(capture_log, capture, 4,
                                     "post-revocation capture protocol", timeout=8)
    denied, capture_text = explicit_capture_denial(capture, capture_log)
    retry_outcome = None
    if not post_request_sent and denied:
        retry_dir = case_dir / "post-revocation-new-source"
        retry_log = case_dir / "post-revocation-new-source.log"
        retry = start_capture(session, capture_client, retry_dir, retry_log)
        retry_rows = wait_capture_rows(retry_log, retry, 2,
                                       "new post-revocation capture source", timeout=8)
        retry_denied, retry_text = explicit_capture_denial(retry, retry_log)
        retry_outcome = {"rows": retry_rows, "denied": retry_denied, "log": retry_text}
        denied = retry_denied
        capture_text = retry_text
        post_request_sent = True
        if retry.poll() is None:
            evidence.stop(retry)
    ready = [row["ready"] for row in capture_rows if "ready" in row]
    redacted = False
    if post_request_sent and len(ready) >= 2:
        with Image.open(ready[-1]) as image:
            redacted = marker_count(markers(image)) == 0
    require(post_request_sent and (denied or redacted),
            (backend, "active capture neither denied nor redacted on revocation",
             capture_rows, capture_text, retry_outcome))

    post_path = case_dir / "after-revocation.png"
    post_capture = {"denied": False, "markers": None}
    try:
        post = recreation.capture(session, session.output, post_path)
        post_capture = {"denied": False, "markers": markers(post)}
        require(marker_count(post_capture["markers"]) == 0,
                (backend, "revoked source sentinel remains in monitor capture", post_capture))
    except (OSError, sp.SubprocessError) as exc:
        post_capture = {"denied": True, "reason": str(exc)}

    # A protected mapped entry can defer retirement until the window unmaps.
    session.send("close", 40)
    wait_for(lambda: not session.lookup(40), session.scene, (backend, "protected window unmap"))
    ended = wait_end(session, backend, effect, "privacy revocation")
    post_draws = effect_receipts(session, backend, effect["seed"], effect["draw_offset"], applied_ns)
    end_draws = effect_receipts(session, backend, effect["seed"], effect["draw_offset"], ended["mono_ns"] + 1)
    require(not post_draws and not end_draws,
            (backend, "style produced real-pass draws after privacy revocation/end",
             post_draws, end_draws, ended))
    end_capture(capture)
    return {"backend": backend, "seed": effect["seed"], "active_draws_before": len(effect["first_draws"]),
            "pre_capture": exported, "pre_output_markers": before_markers,
            "property_after_revocation": protection, "revocation_applied_ns": applied_ns,
            "capture_denial": capture_text, "capture_redacted": redacted, "capture_retry": retry_outcome,
            "post_output_capture": post_capture, "end": ended,
            "draws_after_revocation": len(post_draws), "draws_after_end": len(end_draws)}


def run_overlap(session, backend, manifest, duration, case_dir):
    case_dir.mkdir()
    soak.configure_backend(session, backend, duration, manifest)
    first = open_effect(session, backend, manifest, 50, duration, configure=False)
    second = open_effect(session, backend, manifest, 51, duration, configure=False)
    second_first_ns = second["first_draws"][0]["mono_ns"]
    overlap_draws = wait_for(
        lambda: [row for row in effect_receipts(session, backend, first["seed"],
                                                 first["draw_offset"], second_first_ns)],
        session.hypr, (backend, "both windows drew during overlap"))
    overlap_path = case_dir / "two-active-windows.png"
    def visible_overlap():
        return marker_count(markers(recreation.capture(session, session.output, overlap_path))) > 0

    wait_for(visible_overlap, session.hypr,
             (backend, "overlap positive source sentinel"), timeout=8)

    session.send("close", first["ident"])
    wait_for(lambda: session.lookup(first["ident"]) is None,
             session.hypr, (backend, first["ident"], "unmapped after close"))
    first_end = wait_end(session, backend, first, "retired overlapping owner")
    survivor = wait_for(
        lambda: [row for row in effect_receipts(session, backend, second["seed"],
                                                 second["draw_offset"], first_end["mono_ns"] + 1)],
        session.hypr, (backend, "surviving window draw after sibling retirement"))
    stale = effect_receipts(session, backend, first["seed"], first["draw_offset"],
                            first_end["mono_ns"] + 1)
    require(not stale, (backend, "retired owner drew after lifecycle end", stale, first_end))

    session.send("close", second["ident"])
    wait_for(lambda: session.lookup(second["ident"]) is None,
             session.hypr, (backend, second["ident"], "unmapped after close"))
    second_end = wait_end(session, backend, second, "surviving owner cleanup")
    return {"backend": backend, "first_seed": first["seed"], "second_seed": second["seed"],
            "both_active_receipts": len(overlap_draws), "survivor_draws_after_first_end": len(survivor),
            "first_end": first_end, "second_end": second_end,
            "stale_draws_after_first_end": len(stale), "overlap_capture": str(overlap_path)}


def run_lock(session, backend, manifest, lock_client, capture_client, duration, case_dir):
    case_dir.mkdir()
    effect = open_effect(session, backend, manifest, 60, duration)
    pre_lock_path = case_dir / "before-lock.png"
    def visible_pre_lock():
        found = markers(recreation.capture(session, session.output, pre_lock_path))
        return found if marker_count(found) > 0 else None

    pre_lock_markers = wait_for(visible_pre_lock, session.hypr,
                                (backend, "pre-lock positive source sentinel"), timeout=8)
    lock_log = case_dir / "session-lock.log"
    lock = session.start(lock_log, [str(lock_client)])
    def locked():
        text = lock_log.read_text(errors="replace")
        require(lock.poll() is None, (backend, "session-lock client exited", lock.returncode, text))
        return text if "LOCKED" in text else None

    locked_text = wait_for(locked, session.hypr, (backend, "session lock acquired"), timeout=10)
    locked_ns = time.monotonic_ns()
    time.sleep(0.3)
    draws_during_lock = effect_receipts(session, backend, effect["seed"],
                                        effect["draw_offset"], locked_ns)
    require(not draws_during_lock,
            (backend, "Construction produced a real-pass draw while locked", draws_during_lock))

    capture_dir = case_dir / "locked-output"
    capture_log = case_dir / "locked-capture.log"
    capture = start_capture(session, capture_client, capture_dir, capture_log)
    lock_rows = wait_capture_rows(capture_log, capture, 2,
                                  "locked output capture", timeout=8)
    lock_capture = None
    if len(lock_rows) >= 2 and lock_rows[1] == {"parked": True}:
        require(set(lock_rows[0]) == {"ready", "width", "height", "format"} and
                lock_rows[0]["format"] == "ppm-rgb8",
                (backend, "unexpected locked capture metadata", lock_rows))
        image_path = Path(lock_rows[0]["ready"]).resolve(strict=True)
        require(image_path.parent == capture_dir.resolve(strict=True),
                (backend, "locked capture escaped evidence directory", image_path))
        with Image.open(image_path) as image:
            image = image.convert("RGB")
            require(image.size == (session.monitor()["width"], session.monitor()["height"]),
                    (backend, "unexpected locked output extent", image.size))
            extrema = image.getextrema()
            center = image.getpixel((image.width // 2, image.height // 2))
        require(all(high - low <= 1 for low, high in extrema),
                (backend, "source pixels reached session-lock capture", extrema))
        require(63 <= center[0] <= 73 and 42 <= center[1] <= 52 and 11 <= center[2] <= 21,
                (backend, "lock-surface sentinel missing", center))
        lock_capture = {"outcome": "captured-lock-surface", "center_rgb": list(center),
                        "extrema": extrema, "path": str(image_path)}
        end_capture(capture)
    else:
        denied, text = explicit_capture_denial(capture, capture_log)
        require(denied, (backend, "locked capture had no explicit denial", lock_rows, text,
                         capture.returncode))
        lock_capture = {"outcome": "explicit-capture-protocol-denial", "log": text,
                        "returncode": capture.returncode}

    # The lock client intentionally never unlocks; terminate this private compositor to end it.
    session.hypr.terminate()
    session.hypr.wait(timeout=5)
    lock.wait(timeout=5)
    require(lock.returncode == 0,
            (backend, "lock client did not exit cleanly on private compositor teardown",
             lock.returncode, locked_text))
    return {"backend": backend, "seed": effect["seed"], "pre_lock_markers": pre_lock_markers,
            "locked_ns": locked_ns, "draws_during_lock": len(draws_during_lock),
            "capture": lock_capture,
            "lock_client": "SessionLockClient.c", "unlock_tested": False,
            "teardown": "private compositor terminated while lock remained active"}


def run_backend(output, plugin, manifest, recorder, backend,
                lock_client, capture_client, duration):
    backend_out = output / backend
    backend_out.mkdir()
    with tempfile.TemporaryDirectory(prefix="c.", dir="/tmp") as runtime:
        session = evidence.Session(Path(runtime), backend_out, plugin, recorder, capture_boot=True)
        session.env["HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE"] = "1"
        session.env["HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS"] = "lifecycle"
        try:
            session.boot()
            privacy = run_privacy_revocation(session, backend, manifest, capture_client,
                                              duration, backend_out / "privacy-revocation")
            overlap = run_overlap(session, backend, manifest, duration, backend_out / "overlap")
            lock = run_lock(session, backend, manifest, lock_client, capture_client,
                            duration, backend_out / "lock")
            return {"privacy_revocation": privacy, "overlap": overlap, "lock": lock,
                    "private_instance": getattr(session, "signature", None)}
        finally:
            session.cleanup()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--plugin", required=True, type=Path)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--session-lock-client", required=True, type=Path)
    parser.add_argument("--capture-client", required=True, type=Path)
    parser.add_argument("--recorder")
    parser.add_argument("--duration", type=float, default=DURATION)
    args = parser.parse_args()
    if args.duration <= 0:
        parser.error("--duration must be positive")
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True)
    lock_client = args.session_lock_client.resolve(strict=True)
    capture_client = args.capture_client.resolve(strict=True)
    recorder = evidence.recorder_path(args.recorder)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    digest, files = recreation.package_identity_digest(manifest)
    result = {"status": "not-run", "verdict": "unverified",
              "scope": "private Construction native/package active privacy, lock, and two-window overlap",
              "plugin": str(plugin), "plugin_sha256": evidence.digest(plugin),
              "manifest": str(manifest), "manifest_bundle_sha256": digest,
              "manifest_files": files, "duration_seconds": args.duration,
              "backends": {}, "limitations": [
                  "Private nested KWin -> Hyprland only; does not qualify installed desktop behavior.",
                  "Capture coverage is ext-image-copy-capture plus grim output capture only.",
                  "SessionLockClient intentionally does not unlock; recovery after unlock is not tested.",
                  "Two overlapping windows are a bounded concurrency case, not a stress test.",
                  "Receipts are not physical presentation telemetry or proof of driver reclamation.",
                  "Human visual review remains pending; no visual pass is claimed."]}
    evidence.save(output / "manifest.json", result)
    try:
        for backend in ("native", "package"):
            result["backends"][backend] = run_backend(
                output, plugin, manifest, recorder, backend, lock_client, capture_client, args.duration)
            evidence.save(output / "manifest.json", result)
        result["status"] = "observed"
        evidence.save(output / "manifest.json", result)
        print(json.dumps({"output": str(output), "status": result["status"],
                          "verdict": result["verdict"]}, indent=2))
        return 0
    except Exception as exc:
        result["status"] = "failed"
        result["error"] = str(exc)
        evidence.save(output / "failure.json", result)
        print(f"{output}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
