import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

BIN_DIR = Path(__file__).resolve().parent.parent / "bin"
if str(BIN_DIR) not in sys.path:
    sys.path.insert(0, str(BIN_DIR))

import append_clip  # noqa: E402
import clean_lyrics_proxy  # noqa: E402
import get_volume_mixer  # noqa: E402
import nmcli_backend  # noqa: E402


class TestNmcliBackend(unittest.TestCase):
    def test_split_terse_fields_handles_escaped_colons(self):
        line = r"yes:My\:Home\:5G:84:WPA2"
        self.assertEqual(nmcli_backend.split_terse_fields(line), ["yes", "My:Home:5G", "84", "WPA2"])

    def test_get_networks_deduplicates_and_parses(self):
        sample = "\n".join([
            r"yes:Cafe\:WiFi:72:WPA2",
            "no:Cafe\\:WiFi:45:WPA2",
            "no::90:",
            "no:OpenSpot:61:",
        ])
        with mock.patch("nmcli_backend.subprocess.check_output", return_value=sample) as run_mock:
            buf = io.StringIO()
            with redirect_stdout(buf):
                nmcli_backend.get_networks(rescan=True)

        run_mock.assert_called_once()
        cmd = run_mock.call_args[0][0]
        self.assertIn("--rescan", cmd)
        self.assertEqual(
            json.loads(buf.getvalue()),
            [
                {"connected": True, "name": "Cafe:WiFi", "signalStrength": 72, "security": 1},
                {"connected": False, "name": "OpenSpot", "signalStrength": 61, "security": 0},
            ],
        )

    def test_connect_requires_ssid_and_runs_nmcli(self):
        buf = io.StringIO()
        with redirect_stdout(buf):
            nmcli_backend.connect("")
        self.assertEqual(json.loads(buf.getvalue()), {"ok": False, "error": "Missing SSID."})

        proc_ok = subprocess.CompletedProcess(args=[], returncode=0, stdout="", stderr="")
        with mock.patch("nmcli_backend.subprocess.run", return_value=proc_ok) as run_mock:
            out = io.StringIO()
            with redirect_stdout(out):
                nmcli_backend.connect("HomeNet", "s3cr3t")
        run_mock.assert_called_once_with(
            ["nmcli", "dev", "wifi", "connect", "HomeNet", "password", "s3cr3t"],
            capture_output=True,
            text=True,
        )
        self.assertEqual(json.loads(out.getvalue()), {"ok": True})


class TestVolumeMixer(unittest.TestCase):
    def test_parse_volume(self):
        line = "Volume: front-left: 42598 /  65% / -11.23 dB,   front-right: 42598 /  65% / -11.23 dB"
        self.assertEqual(get_volume_mixer.parse_volume(line), 65)
        self.assertEqual(get_volume_mixer.parse_volume("Volume: unknown"), 100)

    def test_get_sinks_and_inputs_and_combine_toggle(self):
        sinks_out = """
Sink #10
\tName: alsa_output.pci-0000.analog-stereo
\tDescription: Built-in Audio Analog Stereo
\tMute: no
\tVolume: front-left: 32768 /  50% / -18.0 dB
Sink #11
\tName: bluez_output.AA_BB_CC.1
\tDescription: Headphones One
\tMute: no
\tVolume: front-left: 52428 /  80% / -5.8 dB
Sink #12
\tName: bluez_output.11_22_33.1
\tDescription: Very Long Bluetooth Speaker Name Here
\tMute: yes
\tVolume: front-left: 65536 / 100% /  0.0 dB
"""
        inputs_out = """
Sink Input #42
\tVolume: front-left: 49152 /  75% / -7.5 dB
\tMute: no
\tapplication.name = "Firefox Media Player Extended"
"""

        def fake_run(cmd):
            if cmd == ["pactl", "get-default-sink"]:
                return "alsa_output.pci-0000.analog-stereo\n"
            if cmd == ["pactl", "list", "sinks"]:
                return sinks_out
            if cmd == ["pactl", "list", "sink-inputs"]:
                return inputs_out
            return ""

        with mock.patch("get_volume_mixer.run", side_effect=fake_run):
            sinks = get_volume_mixer.get_sinks()
            inputs = get_volume_mixer.get_sink_inputs()

        self.assertEqual(len(sinks), 3)
        self.assertEqual(sinks[0]["label"], "Laptop Speaker")
        self.assertTrue(sinks[0]["is_default"])
        self.assertTrue(sinks[1]["is_bt"])
        self.assertTrue(sinks[2]["label"].endswith("..."))
        self.assertEqual(inputs, [{"id": "42", "name": "Firefox Media Pla...", "volume": 75, "mute": False}])

        with mock.patch("get_volume_mixer.run", side_effect=fake_run), \
             mock.patch("get_volume_mixer.subprocess.run") as sub_run:
            get_volume_mixer.toggle_combine()

        load_calls = [c.args[0] for c in sub_run.call_args_list if len(c.args[0]) >= 2 and c.args[0][1] == "load-module"]
        self.assertEqual(len(load_calls), 1)
        self.assertIn("slaves=bluez_output.AA_BB_CC.1,bluez_output.11_22_33.1", load_calls[0])

    def test_easyeffects_integrated_output_routing(self):
        sinks_out = """
Sink #10
\tName: alsa_output.pci-0000.analog-stereo
\tDescription: Built-in Audio Analog Stereo
\tMute: no
\tVolume: front-left: 32768 /  50% / -18.0 dB
Sink #11
\tName: bluez_output.AA_BB_CC.1
\tDescription: Headphones One
\tMute: no
\tVolume: front-left: 52428 /  80% / -5.8 dB
Sink #88
\tName: easyeffects_sink
\tDescription: Easy Effects Sink
\tMute: no
\tVolume: front-left: 40000 /  61% / -12.0 dB
"""

        def fake_run(cmd):
            if cmd == ["pactl", "get-default-sink"]:
                return "easyeffects_sink\n"
            if cmd == ["pactl", "list", "sinks"]:
                return sinks_out
            if cmd == ["pactl", "list", "sink-inputs"]:
                return ""
            if cmd == ["pactl", "list", "short", "modules"]:
                return ""
            return ""

        with mock.patch("get_volume_mixer.run", side_effect=fake_run), \
             mock.patch("get_volume_mixer.get_easyeffects_output_device", return_value="bluez_output.AA_BB_CC.1"):
            sinks = get_volume_mixer.get_sinks()

        self.assertEqual([s["name"] for s in sinks], [
            "alsa_output.pci-0000.analog-stereo",
            "bluez_output.AA_BB_CC.1",
        ])
        self.assertFalse(sinks[0]["is_default"])
        self.assertTrue(sinks[1]["is_default"])

        with mock.patch("get_volume_mixer.run", side_effect=fake_run), \
             mock.patch("get_volume_mixer.get_live_easyeffects_sink", return_value="alsa_output.pci-0000.analog-stereo"), \
             mock.patch("get_volume_mixer.get_easyeffects_output_device", return_value="alsa_output.pci-0000.analog-stereo"), \
             mock.patch("get_volume_mixer.set_easyeffects_output_device") as set_ee, \
             mock.patch("get_volume_mixer._quit_easyeffects") as quit_ee, \
             mock.patch("get_volume_mixer._start_easyeffects") as start_ee, \
             mock.patch("get_volume_mixer.subprocess.run") as sub_run:
            get_volume_mixer.set_sink("bluez_output.AA_BB_CC.1")

        quit_ee.assert_called_once()
        set_ee.assert_called_once_with("bluez_output.AA_BB_CC.1")
        start_ee.assert_called_once()
        default_calls = [c.args[0] for c in sub_run.call_args_list if c.args[0][:2] == ["pactl", "set-default-sink"]]
        self.assertEqual(default_calls, [["pactl", "set-default-sink", "easyeffects_sink"]])


class TestAppendClip(unittest.TestCase):
    def test_dedup_and_limit_atomic_write(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            hist_path = os.path.join(tmpdir, "clip.json")
            lock_path = os.path.join(tmpdir, "clip.lock")
            with open(hist_path, "w", encoding="utf-8") as f:
                json.dump([f"item-{i}" for i in range(15)], f)

            with mock.patch.object(append_clip, "HISTORY_FILE", hist_path), \
                 mock.patch.object(append_clip, "LOCK_FILE", lock_path), \
                 mock.patch.object(append_clip, "get_current_clipboard", return_value="item-3"):
                append_clip.main()

            with open(hist_path, "r", encoding="utf-8") as f:
                updated = json.load(f)
            self.assertEqual(updated[0], "item-3")
            self.assertEqual(updated.count("item-3"), 1)
            self.assertEqual(len(updated), 15)


class TestCleanLyricsProxy(unittest.TestCase):
    def test_clean_track_and_artist(self):
        track, artist = clean_lyrics_proxy.clean_track_and_artist(
            "ɴɪɢʜᴛ ᴅᴀɴᴄᴇʀ (Official Video)",
            "imase - Topic",
        )
        self.assertEqual(artist, "imase")
        self.assertEqual(track, "night dancer")

        track2, artist2 = clean_lyrics_proxy.clean_track_and_artist(
            "Mitski - My Love Mine All Mine (Slowed + Reverb)",
            "Firefox",
        )
        self.assertEqual(artist2, "Mitski")
        self.assertEqual(track2, "My Love Mine All Mine")

    def test_clean_youtube_url(self):
        self.assertEqual(
            clean_lyrics_proxy.clean_youtube_url("https://youtu.be/dQw4w9WgXcQ?si=abc"),
            "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
        )
        self.assertEqual(
            clean_lyrics_proxy.clean_youtube_url("https://www.youtube.com/watch?v=abc123&t=42s"),
            "https://www.youtube.com/watch?v=abc123",
        )
        self.assertEqual(clean_lyrics_proxy.clean_youtube_url("https://example.com/song"), "")

    def test_parse_json3_events_and_lookup(self):
        json3_data = {
            "events": [
                {"tStartMs": 1000, "dDurationMs": 500, "wWinId": 1, "segs": [{"utf8": "Hello "}]},
                {"tStartMs": 1500, "dDurationMs": 500, "wWinId": 1, "aAppend": 1, "segs": [{"utf8": "world"}]},
                {"tStartMs": 5000, "dDurationMs": 1000, "segs": [{"utf8": "[♪]"}]},
                {"tStartMs": 7000, "dDurationMs": 2000, "segs": [{"utf8": "Next line"}]},
            ]
        }
        captions = clean_lyrics_proxy._parse_json3_events(json3_data)
        self.assertEqual(
            captions,
            [
                {"start_ms": 1000, "end_ms": 2000, "text": "Hello world"},
                {"start_ms": 7000, "end_ms": 9000, "text": "Next line"},
            ],
        )
        self.assertEqual(clean_lyrics_proxy._get_caption_at(captions, 1400)["text"], "Hello world")
        self.assertEqual(clean_lyrics_proxy._get_caption_at(captions, 4500)["text"], "Next line")


if __name__ == "__main__":
    unittest.main()
