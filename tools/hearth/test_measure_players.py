"""Tests for measure_players.py: the figures taken from samples and from the programs' own output.
Nothing here starts a player."""

from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import measure_players as mp


def sample(at_s: float, private_mib: float, cpu_s: float = 0.0) -> mp.Sample:
    return mp.Sample(at_s, int(private_mib * mp.MIB), int((private_mib + 10) * mp.MIB), cpu_s)


class ProcessFigures(unittest.TestCase):
    def test_growth_is_for_each_minute_and_leaves_the_warmup_out(self) -> None:
        # 50 MiB more in the first 10 s, then 1 MiB for each minute.
        samples = [sample(t, 5.0 * t) for t in range(10)]
        samples += [sample(t, 100 + t / 60, cpu_s=0.25 * t) for t in range(10, 71)]
        figures = mp.process_figures(samples, 10)
        self.assertAlmostEqual(figures["growth_kib_per_minute"], 1024, delta=1)
        self.assertEqual(figures["cpu_percent_of_one_core"], 25)
        self.assertEqual(figures["seconds"], 60)

    def test_a_process_that_ended_in_the_warmup_has_no_figures(self) -> None:
        with self.assertRaises(ValueError):
            mp.process_figures([sample(0, 1), sample(1, 1)], 10)

    @unittest.skipUnless(sys.platform.startswith(("linux", "win")), "ps gives no private part")
    def test_reads_a_real_process(self) -> None:
        private, resident, cpu = mp.read_process(os.getpid())
        self.assertGreater(private, mp.MIB)
        self.assertGreater(resident, mp.MIB)
        self.assertGreater(cpu, 0)


class Frames(unittest.TestCase):
    LINE = (
        "qt.scenegraph.time.renderloop: [window 0x5][gui thread] syncAndRender: frame rendered in "
        "{}ms, polish={}, sync=1, render=2, swap=4, perWindowFrameDelta=33"
    )

    def test_work_is_the_frame_without_the_swap(self) -> None:
        lines = [(t / 10, self.LINE.format(8, 1)) for t in range(100)]
        lines.append((10.0, self.LINE.format(37, 30)))
        figures = mp.frame_figures([*lines, (10.1, "another line")], 5)
        self.assertEqual(figures["frames"], 51)
        self.assertEqual(figures["frames_per_second"], 10)
        self.assertEqual(figures["work_ms_p50"], 4)
        self.assertEqual(figures["work_ms_max"], 33)
        self.assertEqual(figures["over_16_ms"], 1)

    def test_percentile_is_a_value_that_was_measured(self) -> None:
        self.assertEqual(mp.percentile([4, 1, 3, 2], 50), 2)
        self.assertEqual(mp.percentile([4, 1, 3, 2], 95), 4)
        self.assertEqual(mp.percentile([7], 95), 7)


class PlayerStatus(unittest.TestCase):
    def test_takes_the_last_line_that_says_playing(self) -> None:
        line = (
            "{} eac3 ch=6 objects=8 placed bursts_pending=48000f underruns={} invalid=0 "
            "sync=+0.0ms worst=-1.5ms corrected=2"
        )
        status = mp.player_status(
            [line.format("playing", 0), line.format("playing", 3), line.format("idle", 9)]
        )
        self.assertEqual(status["underruns"], 3)
        self.assertEqual(status["objects"], 8)
        self.assertEqual(status["worst_sync_ms"], -1.5)
        self.assertEqual(status["corrected"], 2)

    def test_a_player_that_never_played_is_an_error(self) -> None:
        with self.assertRaises(ValueError):
            mp.player_status(["listening on 127.0.0.1:8928"])


class OutputDelay(unittest.TestCase):
    def test_finds_the_start_of_the_change_and_not_a_short_gap(self) -> None:
        levels = [(t / 100, 0.1) for t in range(200)]
        levels[20] = (0.20, 0.0)  # 10 ms of silence is not the change
        levels += [(t / 100, 0.0001) for t in range(200, 260)]
        self.assertAlmostEqual(mp.first_change(levels, 0.1, 0.1, down=True) or 0, 1.9)
        self.assertIsNone(mp.first_change(levels, 2.1, 0.1, down=False))


class Android(unittest.TestCase):
    def test_reads_meminfo_of_new_and_old_versions(self) -> None:
        new = " App Summary\n   Java Heap:     5120    9000\n Graphics:  2048 2048\n"
        figures = mp.parse_meminfo(new + "  TOTAL PSS:    51200     TOTAL RSS:  90000\n")
        self.assertEqual(figures["java_heap_mib"], 5)
        self.assertEqual(figures["total_pss_mib"], 50)
        old = "  Java Heap:  1024\n   TOTAL:    20480   TOTAL SWAP PSS: 0\n"
        self.assertEqual(mp.parse_meminfo(old)["total_pss_mib"], 20)

    def test_reads_gfxinfo(self) -> None:
        text = (
            "Total frames rendered: 240\nJanky frames: 12 (5.00%)\n50th percentile: 9ms\n"
            "90th percentile: 14ms\n95th percentile: 17ms\n99th percentile: 40ms\n"
        )
        figures = mp.parse_gfxinfo(text)
        self.assertEqual((figures["frames"], figures["janky_frames"]), (240, 12))
        self.assertEqual((figures["frame_ms_p50"], figures["frame_ms_p99"]), (9, 40))


if __name__ == "__main__":
    unittest.main()
