#!/usr/bin/env python3
"""Measure what Hearth's players cost: memory, processor time, frame time and output delay.

    measure_players.py player  --player EXE --testserver EXE [--layout 5.1] [--seconds 60] STREAM...
    measure_players.py window  --hearth EXE [--seconds 60] STREAM...
    measure_players.py delay   --hearth EXE --monitor SOURCE STREAM
    measure_players.py android [--serial ID] [--seconds 60]

`player` sends each stream from hearth-testserver to a new hearth-player on this computer. `window`
opens each stream in a new Hearth window. The two read the memory and the processor time of the
process once a second, and leave the first seconds out of the figures (--warmup). `window` also
reads the time of each frame that Qt Quick draws. `delay` (Linux with a PulseAudio or PipeWire
server, and an X display with xdotool) plays a stream in Hearth, operates the volume, pause and
play, and finds each change in the sound that comes out of the monitor SOURCE of the output.
`android` reads the memory and the frame times of the app that is open on a device or an emulator;
start the stream yourself.

Hearth opens with settings of its own for the measurement: a temporary directory on Linux, and on
Windows the registry key, which this saves first and puts back at the end. Close Hearth first,
because a second copy gives its file to the first one.

Nothing here passes or fails a build: the figures belong to the computer that made them. Every
command prints Markdown, and --json writes the figures and the samples. Standard library only.
See docs/player-performance.md.
"""

from __future__ import annotations

import argparse
import array
import contextlib
import ctypes
import json
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import threading
import time
from collections.abc import Callable, Iterator, Sequence
from ctypes import wintypes
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

ANDROID_PACKAGE = "com.iainchesworthlabs.hearth"
WINDOWS_SETTINGS_KEY = r"HKCU\Software\iclforge\Hearth"
MIB = 1024 * 1024

# --- one process's memory and processor time --------------------------------------------------


@dataclass(frozen=True)
class Sample:
    at_s: float  # since the process started
    private_bytes: int  # what only this process holds
    resident_bytes: int  # with the pages that it shares, such as those of Qt
    cpu_s: float  # all its threads, since it started


def _linux_sample(pid: int) -> tuple[int, int, float]:
    private = resident = 0
    for line in Path(f"/proc/{pid}/smaps_rollup").read_text().splitlines():
        name, _, rest = line.partition(":")
        if name in ("Private_Clean", "Private_Dirty", "Private_Hugetlb"):
            private += int(rest.split()[0]) * 1024
        elif name == "Rss":
            resident = int(rest.split()[0]) * 1024
    # The name of the program, in brackets, can hold spaces: the fields are counted after it.
    fields = Path(f"/proc/{pid}/stat").read_text().rpartition(")")[2].split()
    ticks = int(fields[11]) + int(fields[12])
    return private, resident, ticks / os.sysconf("SC_CLK_TCK")


def _windows_sample(pid: int) -> tuple[int, int, float]:
    class Counters(ctypes.Structure):
        _fields_ = [
            ("cb", wintypes.DWORD),
            ("PageFaultCount", wintypes.DWORD),
            ("PeakWorkingSetSize", ctypes.c_size_t),
            ("WorkingSetSize", ctypes.c_size_t),
            ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
            ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
            ("PagefileUsage", ctypes.c_size_t),
            ("PeakPagefileUsage", ctypes.c_size_t),
            ("PrivateUsage", ctypes.c_size_t),
        ]

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)  # type: ignore[attr-defined]
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    kernel.K32GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD]
    kernel.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.c_void_p] * 4
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = kernel.OpenProcess(0x1000 | 0x0010, False, pid)  # QUERY_LIMITED_INFORMATION | VM_READ
    if not handle:
        raise ProcessLookupError(pid)
    try:
        counters = Counters()
        counters.cb = ctypes.sizeof(Counters)
        times = [wintypes.FILETIME() for _ in range(4)]
        if not kernel.K32GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb):
            raise ProcessLookupError(pid)
        if not kernel.GetProcessTimes(handle, *[ctypes.byref(one) for one in times]):
            raise ProcessLookupError(pid)
    finally:
        kernel.CloseHandle(handle)
    used = sum((one.dwHighDateTime << 32) + one.dwLowDateTime for one in times[2:]) / 1e7
    return counters.PrivateUsage, counters.WorkingSetSize, used


def _ps_sample(pid: int) -> tuple[int, int, float]:
    text = subprocess.run(
        ["ps", "-o", "rss=,time=", "-p", str(pid)], capture_output=True, text=True, check=True
    ).stdout.split()
    parts = [float(part) for part in text[1].replace("-", ":").split(":")]
    seconds = 0.0
    for part in parts:
        seconds = seconds * 60 + part
    resident = int(text[0]) * 1024
    return resident, resident, seconds  # ps on macOS does not give the private part


def read_process(pid: int) -> tuple[int, int, float]:
    if sys.platform == "win32":
        return _windows_sample(pid)
    if sys.platform.startswith("linux"):
        return _linux_sample(pid)
    return _ps_sample(pid)


def watch(process: subprocess.Popen[Any], seconds: float, period: float = 1.0) -> list[Sample]:
    """Reads the process each `period` for `seconds`, or until it ends."""
    began = time.monotonic()
    samples: list[Sample] = []
    due = began
    while (now := time.monotonic()) - began < seconds and process.poll() is None:
        try:
            private, resident, cpu = read_process(process.pid)
        except (OSError, ValueError, IndexError):
            break  # it ended between the poll and the read
        samples.append(Sample(round(now - began, 3), private, resident, cpu))
        due += period
        time.sleep(max(0.0, due - time.monotonic()))
    return samples


# --- figures from samples ---------------------------------------------------------------------


def slope_per_minute(samples: Sequence[Sample]) -> float:
    """The least-squares growth of the private memory, in bytes for each minute."""
    if len(samples) < 3:
        return 0.0
    mean_t = statistics.fmean(s.at_s for s in samples)
    mean_m = statistics.fmean(s.private_bytes for s in samples)
    spread = sum((s.at_s - mean_t) ** 2 for s in samples)
    if spread == 0:
        return 0.0
    return 60 * sum((s.at_s - mean_t) * (s.private_bytes - mean_m) for s in samples) / spread


def process_figures(samples: Sequence[Sample], warmup_s: float) -> dict[str, float]:
    settled = [s for s in samples if s.at_s >= warmup_s]
    if len(settled) < 2:
        raise ValueError(f"only {len(settled)} samples after the first {warmup_s:g} s")
    wall = settled[-1].at_s - settled[0].at_s
    return {
        "seconds": round(wall, 1),
        "private_mib": round(statistics.median(s.private_bytes for s in settled) / MIB, 1),
        "peak_private_mib": round(max(s.private_bytes for s in samples) / MIB, 1),
        "resident_mib": round(statistics.median(s.resident_bytes for s in settled) / MIB, 1),
        "growth_kib_per_minute": round(slope_per_minute(settled) / 1024, 1),
        "cpu_percent_of_one_core": round(100 * (settled[-1].cpu_s - settled[0].cpu_s) / wall, 2),
    }


def percentile(values: Sequence[float], percent: float) -> float:
    """The nearest-rank percentile: a value that was measured, and not one between two."""
    ordered = sorted(values)
    return ordered[max(0, math.ceil(percent / 100 * len(ordered)) - 1)]


FRAME = re.compile(r"frame rendered in (\d+)ms, polish=(\d+), sync=(\d+), render=(\d+), swap=(\d+)")


def frame_figures(lines: Sequence[tuple[float, str]], warmup_s: float) -> dict[str, float]:
    """From Qt's own timing lines, with the second at which each arrived."""
    total: list[float] = []
    work: list[float] = []
    times: list[float] = []
    for at, line in lines:
        found = FRAME.search(line)
        if found and at >= warmup_s:
            whole, polish, sync, render, _swap = (float(part) for part in found.groups())
            total.append(whole)
            work.append(polish + sync + render)
            times.append(at)
    if len(times) < 2:
        return {"frames": len(times)}
    return {
        "frames": len(times),
        "frames_per_second": round((len(times) - 1) / (times[-1] - times[0]), 1),
        "work_ms_p50": percentile(work, 50),
        "work_ms_p95": percentile(work, 95),
        "work_ms_max": max(work),
        "with_swap_ms_p95": percentile(total, 95),
        "over_16_ms": sum(1 for one in work if one > 16),
    }


PLAYER_STATUS = re.compile(
    r"(?P<state>\w+) (?P<codec>\S+) ch=(?P<channels>\d+) objects=(?P<objects>\d+).*?"
    r"underruns=(?P<underruns>\d+) invalid=(?P<invalid>\d+) sync=(?P<sync>[+-][\d.]+)ms "
    r"worst=(?P<worst>[+-][\d.]+)ms corrected=(?P<corrected>\d+)"
)


def player_status(lines: Sequence[str]) -> dict[str, Any]:
    """The counters of the last status line that hearth-player printed during the stream."""
    playing = [m for m in map(PLAYER_STATUS.search, lines) if m and m["state"] == "playing"]
    if not playing:
        raise ValueError("hearth-player never said that it plays")
    last = playing[-1]
    return {
        "codec": last["codec"],
        "objects": int(last["objects"]),
        "underruns": int(last["underruns"]),
        "invalid": int(last["invalid"]),
        "worst_sync_ms": float(last["worst"]),
        "corrected": int(last["corrected"]),
    }


# --- running the programs ---------------------------------------------------------------------


class Reader(threading.Thread):
    """Keeps a program's output, with the time at which each line came."""

    def __init__(self, stream: Any, began: float) -> None:
        super().__init__(daemon=True)
        self.lines: list[tuple[float, str]] = []
        self._stream = stream
        self._began = began
        self.start()

    def run(self) -> None:
        for line in self._stream:
            self.lines.append((time.monotonic() - self._began, line.rstrip()))


def end(process: subprocess.Popen[Any]) -> None:
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def wait_for(found: Callable[[], Any], seconds: float, what: str) -> Any:
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        if value := found():
            return value
        time.sleep(0.05)
    raise TimeoutError(what)


def printed(output: Reader, pattern: str) -> str:
    """The first group of `pattern` in a line that the program prints in its first 10 s."""

    def look() -> str | None:
        found = (re.search(pattern, line) for _, line in list(output.lines))
        return next((one[1] for one in found if one), None)

    return str(wait_for(look, 10, f"no line with {pattern}"))


def measure_player(args: argparse.Namespace, stream: Path) -> dict[str, Any]:
    with tempfile.TemporaryDirectory() as scratch:
        # Standard input stays open: hearth-player reads the end of it as "quit".
        player = subprocess.Popen(
            [
                args.player,
                "--device",
                args.device,
                "--layout",
                args.layout,
                "--address",
                "127.0.0.1",
                "--port",
                "0",
                "--no-mdns",
                "--status",
                "1",
                "--state",
                str(Path(scratch, "player")),
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        output = Reader(player.stdout, time.monotonic())
        server = None
        try:
            port = printed(output, r"listening on \S+:(\d+)")
            token = printed(output, r"pairing token (SP:\S+)")
            idle = watch(player, 3)
            server = subprocess.Popen(
                [
                    args.testserver,
                    "--player",
                    f"ws://127.0.0.1:{port}/sendspin",
                    "--token",
                    token,
                    "--play",
                    str(stream),
                    "--seconds",
                    str(args.seconds + 5),
                    "--state",
                    str(Path(scratch, "server")),
                ],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            samples = watch(player, args.seconds)
        finally:
            if server is not None:
                end(server)
            end(player)
    return {
        "stream": stream.name,
        "idle_private_mib": round(idle[-1].private_bytes / MIB, 1),
        **process_figures(samples, args.warmup),
        **player_status([line for _, line in output.lines]),
        "samples": [asdict(s) for s in samples],
    }


@contextlib.contextmanager
def hearth_settings() -> Iterator[dict[str, str]]:
    """An environment in which Hearth has settings of its own, with the first-run dialog seen and
    no search of the network. The person's settings are as they were afterwards."""
    environment = {
        **os.environ,
        "QT_FORCE_STDERR_LOGGING": "1",
        "QT_LOGGING_RULES": "qt.scenegraph.time.renderloop=true",
    }
    with tempfile.TemporaryDirectory() as scratch:
        if sys.platform == "win32":
            saved = Path(scratch, "hearth.reg")
            had = (
                subprocess.run(
                    ["reg", "export", WINDOWS_SETTINGS_KEY, str(saved), "/y"],
                    check=False,
                    capture_output=True,
                ).returncode
                == 0
            )
            subprocess.run(
                ["reg", "delete", WINDOWS_SETTINGS_KEY, "/f"], check=False, capture_output=True
            )
            try:
                for key, name, value in (
                    ("firstRun", "seen", "true"),
                    ("network", "discover", "false"),
                ):
                    subprocess.run(
                        [
                            "reg",
                            "add",
                            f"{WINDOWS_SETTINGS_KEY}\\{key}",
                            "/v",
                            name,
                            "/t",
                            "REG_SZ",
                            "/d",
                            value,
                            "/f",
                        ],
                        check=True,
                        capture_output=True,
                    )
                yield environment
            finally:
                subprocess.run(
                    ["reg", "delete", WINDOWS_SETTINGS_KEY, "/f"], check=False, capture_output=True
                )
                if had:
                    subprocess.run(["reg", "import", str(saved)], check=True, capture_output=True)
        elif sys.platform.startswith("linux"):
            store = Path(scratch, "config", "iclforge", "Hearth.conf")
            store.parent.mkdir(parents=True)
            store.write_text("[firstRun]\nseen=true\n[network]\ndiscover=false\n")
            environment["XDG_CONFIG_HOME"] = str(store.parent.parent)
            environment["XDG_DATA_HOME"] = str(Path(scratch, "data"))
            yield environment
        else:
            raise SystemExit("window and delay need Windows or Linux")


def open_hearth(
    args: argparse.Namespace, environment: dict[str, str], stream: Path
) -> tuple[subprocess.Popen[Any], Reader]:
    process = subprocess.Popen(
        [args.hearth, "--page", args.page, str(stream.resolve())],
        env=environment,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
        errors="replace",
        bufsize=1,
    )
    return process, Reader(process.stderr, time.monotonic())


def measure_window(args: argparse.Namespace, stream: Path) -> dict[str, Any]:
    with hearth_settings() as environment:
        process, output = open_hearth(args, environment, stream)
        try:
            samples = watch(process, args.seconds)
            if process.poll() is not None:
                raise RuntimeError(f"Hearth ended with {process.returncode}: is a copy open?")
        finally:
            end(process)
    return {
        "stream": stream.name,
        "page": args.page,
        **process_figures(samples, args.warmup),
        **frame_figures(output.lines, args.warmup),
        "samples": [asdict(s) for s in samples],
    }


# --- the output delay -------------------------------------------------------------------------

RATE = 48000


class Listener(threading.Thread):
    """Records the monitor source of an output, and knows when each block of it was read."""

    BLOCK = 480  # 10 ms

    def __init__(self, source: str) -> None:
        super().__init__(daemon=True)
        self.levels: list[tuple[float, float]] = []  # monotonic seconds, RMS of the 10 ms before it
        self._process = subprocess.Popen(
            [
                "parec",
                "-d",
                source,
                "--format=float32le",
                "--channels=1",
                f"--rate={RATE}",
                "--raw",
                "--latency-msec=10",
            ],
            stdout=subprocess.PIPE,
        )
        self.start()

    def run(self) -> None:
        assert self._process.stdout is not None
        while len(block := self._process.stdout.read(self.BLOCK * 4)) == self.BLOCK * 4:
            now = time.monotonic()
            samples = array.array("f", block)
            level = math.sqrt(sum(one * one for one in samples) / len(samples))
            self.levels.append((now, level))

    def stop(self) -> None:
        end(self._process)


def first_change(
    levels: Sequence[tuple[float, float]], after: float, loud: float, down: bool
) -> float | None:
    """The seconds from `after` to the first 30 ms on the other side of a tenth of `loud`: silence,
    or for `down` False, sound."""
    run = 0
    began = 0.0
    for at, level in levels:
        if at < after:
            continue
        if (level < loud / 10) == down:
            if run == 0:
                began = at
            run += 1
            if run == 3:
                return began - after
        else:
            run = 0
    return None


def measure_delay(args: argparse.Namespace, stream: Path) -> dict[str, Any]:
    if shutil.which("xdotool") is None or shutil.which("parec") is None:
        raise SystemExit("delay needs xdotool and parec")

    def xdotool(*words: str) -> str:
        return subprocess.run(
            ["xdotool", *words], capture_output=True, text=True, check=True
        ).stdout.strip()

    figures: dict[str, list[float]] = {
        "start": [],
        "quieter": [],
        "louder": [],
        "pause": [],
        "play": [],
    }
    with hearth_settings() as environment:
        listener = Listener(args.monitor)
        opened = time.monotonic()
        process, _ = open_hearth(args, environment, stream)
        try:
            wait_for(lambda: bool(listener.levels) and listener.levels[-1][1] > 1e-3, 30, "sound")
            time.sleep(0.5)  # the block after the first loud one, which first_change() can need
            started = first_change(listener.levels, opened, 1e-2, down=False)
            window = xdotool(
                "search", "--sync", "--onlyvisible", "--name", "^Hearth$"
            ).splitlines()[0]
            _, x_text, y_text, w_text, h_text, *_ = [
                part.partition("=")[2]
                for part in xdotool("getwindowgeometry", "--shell", window).splitlines()
            ]
            x, y, width, height = int(x_text), int(y_text), int(w_text), int(h_text)
            # The transport bar is 48 high at the foot of the window. The volume slider is from 198
            # to 90 from its right edge, and play or pause is 79 from its left.
            quiet = (x + width - 195, y + height - 24)
            loudest = (x + width - 91, y + height - 24)
            pause = (x + 79, y + height - 24)

            def click(at: tuple[int, int]) -> float:
                xdotool("mousemove", str(at[0]), str(at[1]))
                time.sleep(0.2)
                before = time.monotonic()
                xdotool("click", "1")
                return before

            time.sleep(4)  # the queue ahead of the device fills
            for _ in range(args.repeats):
                loud = statistics.median(level for _, level in listener.levels[-100:])
                for name, at, down in (
                    ("quieter", quiet, True),
                    ("louder", loudest, False),
                    ("pause", pause, True),
                    ("play", pause, False),
                ):
                    when = click(at)
                    time.sleep(3)
                    took = first_change(listener.levels, when, loud, down)
                    if took is None:
                        raise RuntimeError(f"no change in the sound in 3 s after {name}")
                    figures[name].append(round(took * 1000))
        finally:
            end(process)
            listener.stop()
    figures["start"].append(round((started or math.nan) * 1000))
    return {
        "stream": stream.name,
        **{f"{name}_ms": statistics.median(taken) for name, taken in figures.items()},
        "taken_ms": figures,
    }


# --- Android ----------------------------------------------------------------------------------


def parse_meminfo(text: str) -> dict[str, float]:
    """`dumpsys meminfo <package>`: the App Summary, whose PSS column comes first."""
    out: dict[str, float] = {}
    for name, key in (
        ("Java Heap", "java_heap_mib"),
        ("Native Heap", "native_heap_mib"),
        ("Graphics", "graphics_mib"),
        ("TOTAL PSS", "total_pss_mib"),
    ):
        if found := re.search(rf"^\s*{name}:\s+(\d+)", text, re.MULTILINE):
            out[key] = round(int(found[1]) / 1024, 1)
    if "total_pss_mib" not in out and (
        found := re.search(r"^\s*TOTAL:\s+(\d+)", text, re.MULTILINE)
    ):
        out["total_pss_mib"] = round(int(found[1]) / 1024, 1)  # Android 10 and older
    return out


def parse_gfxinfo(text: str) -> dict[str, float]:
    """`dumpsys gfxinfo <package>`: the frames drawn since the last reset."""
    out: dict[str, float] = {}
    for pattern, key in (
        (r"Total frames rendered: (\d+)", "frames"),
        (r"Janky frames: (\d+)", "janky_frames"),
        (r"50th percentile: (\d+)ms", "frame_ms_p50"),
        (r"90th percentile: (\d+)ms", "frame_ms_p90"),
        (r"95th percentile: (\d+)ms", "frame_ms_p95"),
        (r"99th percentile: (\d+)ms", "frame_ms_p99"),
    ):
        if found := re.search(pattern, text):
            out[key] = int(found[1])
    return out


def measure_android(args: argparse.Namespace) -> dict[str, Any]:
    adb = [args.adb, *(["-s", args.serial] if args.serial else [])]

    def shell(*words: str) -> str:
        return subprocess.run(
            [*adb, "shell", *words], capture_output=True, text=True, check=True
        ).stdout

    def cpu_ticks() -> int:
        fields = shell("cat", f"/proc/{pid}/stat").rpartition(")")[2].split()
        return int(fields[11]) + int(fields[12])

    pid = shell("pidof", ANDROID_PACKAGE).split()[0]
    shell("dumpsys", "gfxinfo", ANDROID_PACKAGE, "reset")
    began = time.monotonic()
    ticks = cpu_ticks()
    memory: list[dict[str, float]] = []
    while time.monotonic() - began < args.seconds:
        memory.append(parse_meminfo(shell("dumpsys", "meminfo", ANDROID_PACKAGE)))
        time.sleep(args.seconds / 6)
    spent = (cpu_ticks() - ticks) / 100  # USER_HZ, which is 100 on every Android kernel
    wall = time.monotonic() - began
    return {
        "device": shell("getprop", "ro.product.model").strip(),
        "android": shell("getprop", "ro.build.version.release").strip(),
        "emulator": shell("getprop", "ro.kernel.qemu").strip() == "1"
        or shell("getprop", "ro.boot.qemu").strip() == "1",
        "seconds": round(wall, 1),
        **memory[-1],
        "pss_change_mib": round(memory[-1]["total_pss_mib"] - memory[0]["total_pss_mib"], 1),
        "cpu_percent_of_one_core": round(100 * spent / wall, 1),
        **parse_gfxinfo(shell("dumpsys", "gfxinfo", ANDROID_PACKAGE)),
        "samples": memory,
    }


# --- the report -------------------------------------------------------------------------------


def table(rows: Sequence[dict[str, Any]]) -> str:
    names = [k for k in rows[0] if k not in ("samples", "taken_ms")]
    lines = ["| " + " | ".join(names) + " |", "|" + "---|" * len(names)]
    lines += ["| " + " | ".join(str(row.get(name, "")) for name in names) + " |" for row in rows]
    return "\n".join(lines)


def parse(argv: Sequence[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    commands = parser.add_subparsers(dest="command", required=True)

    def add(name: str, help_text: str, seconds: int = 60) -> argparse.ArgumentParser:
        one = commands.add_parser(name, help=help_text)
        one.add_argument("--json", type=Path, help="also write the figures and the samples here")
        one.add_argument(
            "--seconds", type=int, default=seconds, help="how long to watch each stream"
        )
        return one

    player = add("player", "the memory and processor time of hearth-player")
    player.add_argument("--player", required=True)
    player.add_argument("--testserver", required=True)
    player.add_argument(
        "--device", default="null", help="an output of hearth-player (default: null)"
    )
    player.add_argument("--layout", default="5.1")
    window = add("window", "the memory, processor time and frame time of the Hearth window")
    delay = add("delay", "the delay from a control of Hearth to the sound (Linux)")
    delay.add_argument("--monitor", required=True, help="the monitor source of the output")
    delay.add_argument("--repeats", type=int, default=3)
    for one in (window, delay):
        one.add_argument("--hearth", required=True)
        one.add_argument("--page", default="play")
    for one in (player, window):
        one.add_argument("--warmup", type=float, default=15, help="seconds left out of the figures")
    for one in (player, window, delay):
        one.add_argument("streams", nargs="+", type=Path)
    android = add("android", "the memory and frame time of Hearth for Android")
    android.add_argument("--adb", default="adb")
    android.add_argument("--serial")
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse(argv)
    if args.command == "android":
        rows = [measure_android(args)]
    else:
        measure = {"player": measure_player, "window": measure_window, "delay": measure_delay}[
            args.command
        ]
        rows = [measure(args, stream) for stream in args.streams]
    if args.command != "android":
        print(f"{platform.system()} {platform.machine()}, {os.cpu_count()} logical processors\n")
    print(table(rows))
    if args.json:
        args.json.write_text(json.dumps({"command": args.command, "rows": rows}, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
