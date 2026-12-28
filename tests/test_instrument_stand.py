#!/usr/bin/env python3
"""Exercise the Linux stand report with synthetic ALSA snapshots only."""

from contextlib import redirect_stdout
from io import StringIO
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import check_instrument_stand as stand


class StandTests(unittest.TestCase):
    cards = """ 4 [Cardputer      ]: USB-Audio - Cardputer
                       M5Stack Cardputer at usb-0000:00:14.0-1, full speed
11 [SEQTRAK        ]: USB-Audio - Yamaha SEQTRAK
"""
    devices = """22: [ 4- 0]: raw midi
 23: [ 4]   : control
 61: [11- 2]: raw midi
"""
    clients = """Client  32 : "Cardputer" [Kernel Legacy]
  Port   0 : "Cardputer MIDI 1" (RWeX) [In/Out]
Client 129 : "REAPER" [User Legacy]
  Port   2 : "Virtual RawMIDI" (-We-) [Out]
  Port  12 : "Virtual RawMIDI 2" (R-e-) [In]
Client 145 : "PipeWire-RT-Event" [User UMP MIDI2]
  Port   0 : "input" (rwe-) [In/Out]
"""

    def test_raw_midi_and_named_sequencer_ports_are_separate(self):
        report = stand.report(self.cards, self.devices, self.clients)
        self.assertIn("Cardputer · hw:4,0", report)
        self.assertIn("SEQTRAK · hw:11,2", report)
        self.assertIn("REAPER · 129:2, 129:12", report)
        self.assertNotIn("145:0", report)
        self.assertIn("DIN", report)
        self.assertNotIn("PASS", report)

    def test_audio_only_and_similarly_named_adapters_are_not_a_stand(self):
        cards = self.cards + """ 7 [Cardputer      ]: Virtual - Cardputer
 8 [ESP32          ]: USB-Audio - M5Stack ESP32
 9 [MySEQTRAK      ]: USB-Audio - MySEQTRAK
"""
        devices = """22: [ 4- 0]: digital audio playback
 23: [11]   : control
 24: [ 7- 0]: raw midi
 25: [ 8- 0]: raw midi
 26: [ 9- 0]: raw midi
"""
        report = stand.report(cards, devices, self.clients.replace('"REAPER"', '"Virtual RawMIDI"'))
        self.assertNotIn("hw:", report)
        self.assertNotIn("129:", report)
        self.assertIn("REAPER · имя не видно", report)

    def test_replug_and_duplicate_names_keep_all_ports(self):
        cards = self.cards + "12 [Cardputer_1    ]: USB-Audio - Cardputer\n"
        report = stand.report(cards, self.devices + "62: [12- 0]: raw midi\n", "")
        self.assertIn("Cardputer · hw:4,0, hw:12,0", report)
        self.assertIn("несколько", report)
        self.assertNotIn("hw:4,0", stand.report(cards, "62: [12- 0]: raw midi\n", ""))

    def test_unavailable_inventory_is_not_an_empty_inventory(self):
        report = stand.report(None, None, self.clients)
        self.assertIn("Cardputer · нет данных", report)
        self.assertIn("REAPER · 129:2", report)
        report = stand.report(self.cards, self.devices, None)
        self.assertIn("SEQTRAK · hw:11,2", report)
        self.assertIn("REAPER · нет данных", report)
        self.assertIn("SEQTRAK · порт не виден", stand.report("", "", ""))

    def test_command_reads_only_proc_inventory_and_signals_incomplete_data(self):
        for clients, status in (("", 0), (PermissionError(), 2)):
            snapshot = [self.cards, self.devices, clients]
            with patch.object(Path, "read_text", autospec=True, side_effect=snapshot) as read:
                output = StringIO()
                with redirect_stdout(output):
                    self.assertEqual(stand.main(), status)
            self.assertEqual([call.args[0].as_posix() for call in read.call_args_list],
                             ["/proc/asound/cards", "/proc/asound/devices",
                              "/proc/asound/seq/clients"])
            self.assertIn("Cardputer · hw:4,0", output.getvalue())


if __name__ == "__main__":
    unittest.main()
