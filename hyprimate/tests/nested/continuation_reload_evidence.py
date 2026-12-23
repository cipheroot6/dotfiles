"""Private synchronous unload, observer-free repair, and reload evidence.

Called only by first_export_continuation_evidence's patched private session.  The
later ext-copy image corroborates the scene; it is not the repair-buffer read.
"""
import json
import os
from pathlib import Path
import signal
import re
import time


def unload_at_composed(base, session, out, plugin, client, instance, monitor, version,
                       configuration, stock, stock_file, manifest):
    require = base.require
    evidence = base.evidence
    output = session.output

    def events():
        return base.rows(out)

    def reload_rows():
        return [row for row in events() if row['kind'] == 'test reload']

    def one(rows, phase, **fields):
        matches = [r for r in rows if r.get('phase') == phase and
                   all(r.get(k) == str(v) for k, v in fields.items())]
        require(len(matches) == 1, ('missing or ambiguous reload receipt', phase, fields, matches))
        return matches[0]

    def old_submission(row):
        return {key: row.get('old_' + key) for key in base.SUBMISSION_FIELDS}

    def same(a, b):
        return base.same_submission(a, b)

    def joined(rows, phase, submission):
        matches = [r for r in rows if r.get('phase') == phase and same(r, submission)]
        require(len(matches) == 1, ('missing or ambiguous joined receipt', phase, matches))
        return matches[0]

    def ordered(rows, *items):
        indices = [rows.index(item) for item in items]
        require(indices == sorted(indices) and len(set(indices)) == len(indices),
                ('unexpected receipt order', indices, items))

    def maps():
        text = Path(f'/proc/{session.hypr_pid}/maps').read_text()
        return [line for line in text.splitlines() if line.split(maxsplit=5)[-1].startswith('/opt/hyprimate.so')]

    def identity():
        st = plugin.stat()
        return dict(device=st.st_dev, inode=st.st_ino, size=st.st_size,
                    sha256=evidence.construction.digest(plugin))

    def mapped_identity(lines, item):
        require(lines, 'plugin mapping absent')
        for line in lines:
            fields = line.split(maxsplit=5)
            major, minor = (int(value, 16) for value in fields[3].split(':'))
            require(fields[5] == '/opt/hyprimate.so' and int(fields[4]) == item['inode'] and
                    os.makedev(major, minor) == item['device'], ('unexpected plugin mapping', line, item))

    def plugin_list():
        return json.loads(session.hc('-j', 'plugin', 'list'))

    def quiescent():
        # Poll only compositor log and /proc; no IPC or client stimulus before repair.
        rows = reload_rows()
        triggers = [r for r in rows if r.get('phase') == 'trigger']
        if len(triggers) != 1:
            return None
        return rows if any(r.get('phase') == 'completed' for r in rows[rows.index(triggers[0]) + 1:]) and not maps() else None

    artifact = identity()
    initial_plugins = plugin_list()
    require(len(initial_plugins) == 1 and initial_plugins[0]['name'].lower() == 'hyprimate',
            ('unexpected initial plugin registry', initial_plugins))
    mapped_identity(maps(), artifact)
    before = base.audit_no_capture(out)
    ready = base.unique_event(events(), 'test ready', output=output)

    # There must be no IPC, capture, repaint, or other client command in this interval.
    session.send('open', base.OWNER, width=240, height=160, construction='light')
    evidence.until(quiescent, session.hypr)
    no_capture_after_repair = base.audit_no_capture(out)
    all_events = events()
    trace = [r for r in all_events if r['kind'] == 'test reload']
    triggers = [r for r in trace if r.get('phase') == 'trigger']
    require(len(triggers) == 1, ('expected exactly one guarded unload', triggers))
    trigger = triggers[0]
    dirty = trigger
    require(base.valid_submission(dirty) and dirty['output'] == output and
            int(dirty['observer_generation']) > 0 and dirty['epoch'] == dirty['live_epoch'],
            ('invalid trigger identity', trigger))
    dirty_trace = [r for r in trace if r.get('output') == output and same(r, dirty)]
    acquired = joined(dirty_trace, 'acquired', dirty)
    draw = joined(dirty_trace, 'draw', dirty)
    reservation = joined(dirty_trace, 'reservation', dirty)
    pixels = joined(dirty_trace, 'pixels', dirty)
    composed = joined(dirty_trace, 'composed', dirty)
    detached = joined(dirty_trace, 'detached', dirty)
    revoked = joined(dirty_trace, 'revoked', dirty)
    rejection = joined(dirty_trace, 'result', dirty)
    require(acquired['admitted'] == '1' and int(draw['token']) > 0 and
            pixels['marker'] == '1' and pixels['background'] == '0' and
            pixels['digest'] == base.mask_digest((255, 0, 255, 255)) and
            composed['mode'] == '1' and composed['observer_generation'] == trigger['observer_generation'] and
            detached['observer_generation'] == '0' and revoked['observer_generation'] == '0' and
            int(revoked['cleanup']) > 0 and same(old_submission(revoked), dirty) and
            rejection['mode'] == '1' and rejection['result'] == '1' and rejection['commit_id'] == '0',
            ('dirty frame was not synchronously revoked and rejected', dirty_trace))
    earlier_positive = [r for r in trace[:trace.index(pixels)] if r.get('phase') == 'pixels' and r.get('marker') == '1']
    require(not earlier_positive, ('unload did not arm on the first positive dirty read', earlier_positive))
    ordered(trace, acquired, draw, reservation, pixels, composed, trigger, revoked, detached, rejection)
    owners = [r for r in trace[:trace.index(draw)] if r.get('phase') == 'owner' and
              r.get('output') == output and r.get('output_id') == dirty['output_id'] and
              r.get('incarnation') == dirty['incarnation'] and r.get('epoch') == dirty['epoch'] and
              int(r['submission']) < int(dirty['submission']) and r.get('owner') == pixels['owner'] and
              r.get('observer_generation') == trigger['observer_generation'] and int(r.get('token', '0')) > 0]
    require(owners and int(ready['submission']) < int(owners[0]['submission']),
            ('no earlier accepted synthetic owner', owners))
    owner_receipt = owners[0]
    require(detached['token'] == owner_receipt['token'] and trigger['token'] == draw['token'],
            ('owner and draw tokens were not retained separately', owner_receipt, draw, detached))
    candidates = [r for r in all_events if r['kind'] == 'candidate painted' and
                  r.get('output') == dirty['monitor'] and r.get('incarnation') == dirty['incarnation'] and
                  r.get('submission') == dirty['submission'] and r.get('token') == draw['token']]
    require(len(candidates) == 1 and int(candidates[0]['generation']) > 0 and
            int(candidates[0]['declaration']) >= 0, ('missing candidate generation/declaration', candidates))
    candidate = candidates[0]
    ordered(all_events, draw, reservation, candidate, pixels, composed, trigger, revoked, rejection)
    dirty_commits = [r for r in all_events if r['kind'] in ('committed', 'test commit') and
                     r.get('incarnation') == dirty['incarnation'] and r.get('submission') == dirty['submission']]
    require(not dirty_commits, ('dirty submission committed', dirty_commits))

    post = trace[trace.index(rejection) + 1:]
    acquisitions = [r for r in post if r.get('phase') == 'acquired']
    require(acquisitions, 'no observer-free repair acquisition')
    repair = acquisitions[0]
    require(base.valid_submission(repair) and repair['observer_generation'] == '0' and
            repair['admitted'] == '0' and repair['repair'] == '1' and
            repair['output_id'] == dirty['output_id'] and repair['incarnation'] == dirty['incarnation'] and
            int(repair['submission']) > int(dirty['submission']) and int(repair['epoch']) > int(dirty['epoch']),
            ('first acquisition was not the observer-free repair', repair, dirty))
    transfer = joined(post, 'transferred', repair)
    plan = joined(post, 'plan', repair)
    scene = joined(post, 'scene', repair)
    clean_pixels = joined(post, 'pixels', repair)
    repair_composed = joined(post, 'composed', repair)
    repair_result = joined(post, 'result', repair)
    completion = joined(post, 'completed', repair)
    attempts = [r for r in trace[trace.index(trigger) + 1:trace.index(completion)]
                if r.get('phase') == 'backend_attempt']
    require(len(attempts) == 1, ('backend attempt before, or duplicate during, first repair', attempts))
    attempt = attempts[0]
    backend_result = one(post, 'backend_result', attempt=attempt['attempt'])
    require(same(attempt, repair) and same(backend_result, repair) and
            attempt['state_buffer'] == repair['buffer'] and attempt['observer_generation'] == '0' and
            attempt['admitted'] == '1' and attempt['repair'] == '0' and backend_result['success'] == '1' and
            transfer['observer_generation'] == '0' and transfer['cleanup'] == revoked['cleanup'] and
            same(old_submission(transfer), dirty) and completion['cleanup'] == revoked['cleanup'] and
            same(old_submission(completion), dirty) and
            plan['admitted'] == '0' and plan['repair'] == '1' and
            scene['full'] == '1' and clean_pixels['full'] == '1' and clean_pixels['marker'] == '0' and
            clean_pixels['background'] == '1' and
            clean_pixels['digest'] == base.mask_digest((*base.BASE_RGB, 255)) and
            repair_composed['observer_generation'] == '0' and repair_composed['mode'] == '1' and
            repair_result['observer_generation'] == '0' and repair_result['mode'] == '1' and
            repair_result['result'] == '3' and repair_result['commit_id'] == '0',
            ('invalid first repair', repair, transfer, plan, scene, clean_pixels, attempt, backend_result,
             repair_composed, repair_result, completion))
    ordered(trace, rejection, repair, transfer, plan, scene, clean_pixels, repair_composed,
            attempt, backend_result, repair_result, completion)
    forbidden = [r for r in trace[trace.index(trigger) + 1:trace.index(completion)]
                 if r.get('phase') in ('reservation', 'queued')]
    require(not forbidden, ('paint or queued submission intervened', forbidden))

    # Both teardown and repair are complete before this first post-Open IPC.
    absent_registry = plugin_list()
    require(not absent_registry and not maps(), ('old plugin still loaded', absent_registry, maps()))
    session.plugin_loaded = False
    owner = session.lookup(base.OWNER)
    require(owner and owner['at'] == [160, 160] and owner['size'] == [240, 160] and
            owner['monitor'] == monitor['id'], ('owner did not remain mapped', owner))
    require(identity() == artifact, 'sealed plugin artifact changed before reload')
    session.hc('plugin', 'load', str(plugin))
    session.plugin_loaded = True
    require(identity() == artifact, 'sealed plugin artifact changed during reload')
    mapped_identity(maps(), artifact)
    reloaded_registry = plugin_list()
    require(len(reloaded_registry) == 1 and reloaded_registry[0]['name'].lower() == 'hyprimate',
            ('ordinary reload did not install plugin', reloaded_registry))
    subscriptions = [r for r in reload_rows() if r.get('phase') == 'subscribe']
    require(len(subscriptions) == 2 and int(subscriptions[0]['observer_generation']) == int(trigger['observer_generation']) and
            int(subscriptions[1]['observer_generation']) > int(subscriptions[0]['observer_generation']),
            ('reload did not establish a fresh observer generation', subscriptions))

    # Freshness stimulus is permissible only after the first repair and real reload.
    session.send('generation', base.OWNER, generation=1)
    os.kill(session.wallpaper_process.pid, signal.SIGUSR1)
    reload_generation = subscriptions[1]['observer_generation']

    def clean_commit():
        rows = reload_rows()
        for sample in rows:
            if sample.get('phase') != 'pixels' or sample.get('marker') != '0' or sample.get('background') != '1':
                continue
            results = [r for r in rows if r.get('phase') == 'result' and same(r, sample) and
                       r.get('observer_generation') == reload_generation and r.get('result') == '3' and
                       r.get('mode') == '1' and r.get('commit_id') == '0' and rows.index(r) > rows.index(sample)]
            if results and rows.index(sample) > rows.index(subscriptions[1]):
                return sample, results[0]
        return None

    fresh_sample, fresh_result = evidence.until(clean_commit, session.hypr)
    fresh_trace = reload_rows()
    fresh_acquired = joined(fresh_trace, 'acquired', fresh_sample)
    fresh_composed = joined(fresh_trace, 'composed', fresh_sample)
    fresh_attempt = joined(fresh_trace, 'backend_attempt', fresh_sample)
    fresh_backend = one(fresh_trace, 'backend_result', attempt=fresh_attempt['attempt'])
    require(base.valid_submission(fresh_sample) and fresh_sample['owner'] == pixels['owner'] and
            fresh_acquired['observer_generation'] == reload_generation and fresh_acquired['admitted'] == '1' and
            fresh_acquired['repair'] == '0' and fresh_composed['mode'] == '1' and
            fresh_attempt['state_buffer'] == fresh_sample['buffer'] and same(fresh_backend, fresh_sample) and
            fresh_backend['success'] == '1' and int(fresh_sample['submission']) > int(repair['submission']),
            ('post-reload sample did not reach the backend as a fresh ordinary buffer',
             fresh_sample, fresh_acquired, fresh_composed, fresh_attempt, fresh_backend))
    ordered(fresh_trace, subscriptions[1], fresh_acquired, fresh_sample, fresh_composed,
            fresh_attempt, fresh_backend, fresh_result)
    owner_after = session.lookup(base.OWNER)
    require(owner_after and owner_after['address'] == owner['address'] and owner_after['pid'] == owner['pid'],
            ('owner changed during reload', owner, owner_after))
    before_capture = base.audit_no_capture(out)
    capture = base.ParkedCapture(session, client)
    try:
        requested_ns = time.monotonic_ns()
        image = capture.capture()
        ready_ns = time.monotonic_ns()
        require(image.crop(base.MARKER_BOX).tobytes() == bytes(base.BASE_RGB) * (32 * 16),
                'corroborating capture marker patch differs from opaque background')
        pixels_image = list(image.getdata())
        require((255, 0, 255) not in pixels_image, 'magenta pixel survived in capture')
        # The fixed owner print contains an independent pink generation-1 L.
        sentinel = image.crop((330, 260, 400, 320))
        require(sum(1 for r, g, b in sentinel.getdata() if abs(r - 240) <= 3 and abs(g - 25) <= 3 and abs(b - 186) <= 3) >= 50,
                'corroborating capture lacks the synthetic owner sentinel')
        captured_events = events()
        copies = [r for r in captured_events if r['kind'] == 'test copy']
        require(len(copies) == 1, ('expected one real copy receipt', copies))
        copy = copies[0]
        key = {name: copy[name] for name in ('monitor', 'output', 'incarnation', 'submission', 'epoch', 'buffer')}
        mask = base.unique_event(captured_events, 'test mask', **key)
        commit = base.unique_event(captured_events, 'test commit', **key)
        require(copy['output'] == output and copy['monitor'] == dirty['monitor'] and
                copy['incarnation'] == dirty['incarnation'] and int(copy['epoch']) > int(dirty['epoch']) and
                int(copy['backing']) != 0 and copy['backing'] == commit['backing'] and
                mask['marker'] == '0' and mask['digest'] == base.mask_digest((*base.BASE_RGB, 255)),
                ('capture source lacks clean committed backing', copy, mask, commit))
        ordered(captured_events, completion, subscriptions[1], fresh_sample, fresh_result, mask, commit, copy)
        request = base.audit_first_capture(out)
        log = (out / 'parked-capture.log').read_text(errors='replace')
        frame_id = re.search(r'ext_image_copy_capture_frame_v1[@#](\d+)\.capture\(', request)
        created = re.search(r'ext_image_copy_capture_session_v1[@#](\d+)\.create_frame\('
                            r'[^\n]*ext_image_copy_capture_frame_v1[@#](\d+)', log)
        require(frame_id and created and created[1] == copy['session'] and
                frame_id[1] == created[2] == copy['frame'], ('copy protocol identity mismatch', copy, request))
    finally:
        capture.close()
    base.audit_first_capture(out)
    return dict(kind='guarded-unload-first-observer-free-repair-reload', instance=instance,
                monitor=monitor, owner=owner, version=version, configuration=configuration,
                artifact=artifact, initial_plugins=initial_plugins, absent_plugins=absent_registry,
                reloaded_plugins=reloaded_registry, owner_acceptance=owner_receipt, candidate=candidate,
                dirty=dict(acquired=acquired, draw=draw, reservation=reservation, pixels=pixels,
                           composed=composed, trigger=trigger, revoked=revoked, detached=detached, rejection=rejection),
                repair=dict(acquired=repair, transfer=transfer, plan=plan, scene=scene, pixels=clean_pixels,
                            composed=repair_composed, backend_attempt=attempt, backend_result=backend_result,
                            result=repair_result, completion=completion),
                subscriptions=subscriptions, fresh_sample=fresh_sample, fresh_result=fresh_result,
                first_copy=copy, copy_mask=mask, copy_commit=commit, protocol_request=request,
                no_capture_before_open=before, no_capture_after_repair=no_capture_after_repair,
                no_capture_before_capture=before_capture, request_interval_monotonic_ns=[requested_ns, ready_ns],
                capture_sha256=evidence.construction.digest(out / 'capture/capture-1.ppm'),
                host_sha256=evidence.construction.digest(Path('/opt/bin/Hyprland')),
                plugin_sha256=artifact['sha256'], stock_plugin_sha256=stock['plugin_sha256'],
                stock_observations_sha256=evidence.construction.digest(stock_file),
                fixture_sha256={name: evidence.construction.digest(manifest.parent / name) for name in base.FIXTURE},
                limitations=('Private synchronous lifecycle on one nested Wayland output only; the later image is '
                             'not the repair-buffer read. Not async cancellation, physical presentation, or '
                             'proof for every swapchain buffer.'))
