# Phase 0 spikes: Windows Crucible

These are small experiments for [Crucible on Windows](../../../docs/platforms/windows-demo.md). Each one answers one question, and this page has the answers. They are not part of the build, and no other code uses them.

In PowerShell, from the repository root:

```powershell
cmake -S apps/crucible/spikes -B D:/aa-wt-builds/spikes -G Ninja `
      "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/windows.msvc.toolchain.cmake" `
      -DICLFORGE_BUILD_HEARTH=OFF
cmake --build D:/aa-wt-builds/spikes
```

- The path of the toolchain must be absolute.
- `ICLFORGE_BUILD_HEARTH=OFF` is necessary, because the vcpkg libraries of Hearth are not there.
- With `-DICLFORGE_SPIKES_WITH_LIBRARY=OFF`, only `tone_player`, `s1_taps`, `s5_latency` and `period_probe` build. They use WASAPI directly.

## S1: process-loopback taps (`s1_taps`, `tone_player`)

`tone_player <hz> [device-substring] [seconds]` plays one sine. `s1_taps` starts some of them with different frequencies (250 Hz, 500 Hz, 750 Hz and so on), and captures each process separately. It prints the frames each second, the RMS and the frequency of each capture. Thus you can see that the captures do not mix.

```
s1_taps --list                          audio sessions on every active render endpoint
s1_taps --spawn N [--device SUBSTR]     tap N players (rendering to SUBSTR, default endpoint if omitted)
        [--mute-at S] [--unmute-at S]   mute tap 0's session through ISimpleAudioVolume
        [--exclusive-at S]              Initialize the default endpoint in exclusive mode
        [--probe-at S]                  IsFormatSupported(EXCLUSIVE) only, no Initialize
        [--taps-first]                  open the taps before the players start (spawn suspended)
        [--channels 2|6|8]              format requested from the tap
        [--pid P]...                    tap an existing process (repeatable)
        [--seconds S]                   how long to tap (default 8)
```

### Results, 2026-09-03

The computer had Windows 11 Pro for Workstations 10.0.26200. The default output was a Realtek analogue output, and the virtual output of FxSound was not in use.

| Question | Arguments | Answer |
|---|---|---|
| Can we capture each process separately? | `--spawn 4`, `--spawn 16 --device FxSound` | **Yes.** Each capture had only the tone of its process, with 16 captures at the same time and no lost data. The first packet came in less than 20 ms. |
| What is the format? | All | The format that you ask for. Float32 at 48 kHz operated with 2 and with 8 channels. `GetMixFormat` is not available. |
| Does the capture continue if the session is muted? | `--mute-at 3 --unmute-at 6` | **No.** The capture was silent also. |
| Does it continue if the application plays to a different output? | `--device FxSound` | **Yes.** The silent device of Crucible uses this. |
| Does it continue if we open a *different* output in exclusive mode? | `--device FxSound --exclusive-at 4` | **Yes.** This is the usual configuration of Crucible. |
| What occurs if we open the output of the applications in exclusive mode? | `--exclusive-at 4` | **Windows refuses with `AUDCLNT_E_DEVICE_IN_USE`, and also stops the streams of the applications.** |
| Is it safe to ask if the exclusive mode is available? | `--probe-at 3` | **Yes.** `IsFormatSupported(EXCLUSIVE)` does not stop the applications. Only `Initialize` does. |
| Can the capture start before the application plays? | `--taps-first` | **Yes.** The first packet came in less than 10 ms. |

### What this means for the plan

- It is not necessary to have a driver to capture each application, and the number is not a limit.
- Crucible cannot mute the applications, because their captures are then silent. It needs a silent output, which is [the null-sink driver](../../../docs/platforms/windows-driver-acx.md).
- **Do not call `Initialize` in exclusive mode on an output that is in use.** First make sure that the default output is the silent device and that the applications use it.
- Crucible can start the capture when a session appears in the list, before it plays.

### Through the library (`s1_library_tap`), 2026-09-03

The same test with `iclforge::audio::Capture::start_process_loopback` and `iclforge::audio::DeviceWatcher` passed:

| Check | Result |
|---|---|
| A process id that does not exist | The library refused it: "no process has the requested id". |
| A tone of 440 Hz, for four seconds | -15.1 dBFS, about 434 Hz, 48 000 frames each second, no lost data |
| The time before the first packet | The library added 991 frames of silence. |
| The device watcher | It started and stopped correctly. |

## S4: encoder throughput (`s4_throughput`)

This spike does the work of Crucible for each frame, with `iclforge::ac3`. It mixes 16 inputs (15 stereo and one 7.1) into 10 objects and a bed of 5 speakers. It moves the objects, encodes 15 objects with `AtmosEncoder::encode_frame`, and packs the result with `Eac3BurstPacker`. Each mode has 20 s of audio.

### Results, 2026-09-03

The build was RelWithDebInfo with MSVC 14.51, and no other work was in progress on the computer.

| Mode | Time available | p50 | p99 | Maximum | p99, part of the time | Stream |
|---|---|---|---|---|---|---|
| 6 blocks, 448 kb/s (the default) | 32.00 ms | 1.09 ms | 1.79 ms | 1.86 ms | 5.6 % | 448 kb/s |
| 6 blocks, 640 kb/s | 32.00 ms | 1.54 ms | 1.90 ms | 1.98 ms | 5.9 % | 640 kb/s |
| 3 blocks, 640 kb/s | 16.00 ms | 0.86 ms | 1.15 ms | 1.95 ms | 7.2 % | 640 kb/s |
| 2 blocks, 1024 kb/s | 10.67 ms | 0.63 ms | 1.00 ms | 1.15 ms | 9.3 % | 1023 kb/s |
| 1 block, 1536 kb/s | 5.33 ms | 0.44 ms | 0.72 ms | 0.90 ms | 13.5 % | 1536 kb/s |
| 1 block, 2048 kb/s | 5.33 ms | 0.44 ms | 0.73 ms | 0.98 ms | 13.7 % | 2046 kb/s |
| 1 block, 3072 kb/s | 5.33 ms | 0.43 ms | 0.70 ms | 0.79 ms | 13.1 % | 3072 kb/s |

The encoder **refused** one block at 640 kb/s, because the metadata of 15 objects does not fit into so short a frame. The lowest rate that operated is 1536 kb/s, so the low-latency mode uses it.

### What this means for the plan

- The encoder is sufficiently fast. In the usual mode, it needs less than a tenth of the time.
- The low-latency mode needs about 1.5 Mb/s. HDMI can carry it, because E-AC-3 bursts have up to 6.144 Mb/s. The receiver and the capture cause most of the latency, and not the encoder.

## S5: end-to-end latency (`s5_latency`, `period_probe`, `Measure-Latency.ps1`)

`s5_latency <runner-pid> [null-sink-substring] [seconds]` measures the latency of Crucible. It plays tones of 5 ms into the silent device, at random intervals of 180 to 320 ms. `crucible-run` (the given pid) captures, encodes and plays them.

The spike also captures the output of `crucible-run`, and compares the times with the same clock. The `RESULT` line has the mean, the median, the spread and the count. With `self` as the pid, it measures only the capture. The result does not include the DAC and the receiver.

`Measure-Latency.ps1 -Runner <crucible-run.exe> -Spike <s5_latency.exe> [-NullSink FxSound] [-Seconds 20] [-Pin stereo]` measures four configurations: the usual and the low-latency mode, each one with and without the codec.

`period_probe [device-name-substring] [channels]` shows the buffer periods that an output offers in shared mode (`IAudioClient3::GetSharedModeEnginePeriod`). The low-latency option of `MonitorSink` uses them.

### Results, 2026-09-03

The silent device was the FxSound output, and Crucible played to the Realtek output in stereo. Each run had 77 tones in 20 s. The capture alone (`self`) needs 15 ms on FxSound and 19 ms on Realtek.

| Configuration | Capture to capture |
|---|---|
| Usual frames, with the codec | About 127 ms |
| Usual frames, without the codec | About 125 ms |
| Low latency, with the codec | 110 to 114 ms |
| Low latency, without the codec | 102 to 112 ms |

Two runs of the same configuration can be 15 ms different. The Realtek output offers only one period in shared mode: 480 frames (10 ms), with a buffer of 22 ms.

### What this means for the plan

- The encoder adds only 1 to 2 ms. The capture (about 15 ms) and the length of the frame cause a fixed part.
- A shorter period needs an output that offers one, or PCM in exclusive mode, which would need new code.
- The path to a receiver does not have the delays of the PCM output. The latency of the receiver itself is not known. A receiver played such a stream correctly ([Crucible on Windows](../../../docs/platforms/windows-demo.md)).
