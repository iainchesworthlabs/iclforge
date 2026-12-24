# Security Policy

## Supported versions

ICL Forge is before version 1.0 and is in active development. Security corrections go into the `main` branch and into the next release. There are no branches with long-term support.

## Threat model

Before you use this decoder with input that you do not control, read the [threat model](https://iainchesworthlabs.github.io/iclforge/threat-model/). It describes these subjects:

- The input that the project does not trust. This includes the AC-3, E-AC-3, AC-4 and TrueHD/MLP streams, and the MP4, Matroska and MPEG-TS containers. It also includes the object metadata, the AC-4 content signatures, WAV and ADM files, OSC packets and Sendspin messages.
- The memory safety, and the interfaces with raw pointers: the C API, the WASM bindings and the JNI bridge.
- The resource limits for each access unit, and the effect of a hostile `frmsiz`.
- The gaps, and those that you must close in your own program.

## Reporting a vulnerability

Report a security vulnerability privately. Do not open a public GitHub issue.

Open a private report in [GitHub Security Advisories](https://github.com/iainchesworthlabs/iclforge/security/advisories/new). Only the maintainer sees it. Include this information if you can:

- The component: the encoder, the decoder, the CLI, the GUI or an input format.
- The steps to cause the problem, or a stream that causes it.
- The effect, such as a crash, memory corruption or incorrect output.

If you use the library in your own program, two more items help:

- The input itself. A file from a fuzzer is best, and it becomes a permanent test (`fuzz/regressions/`).
- The function that you called. The decode functions that allocate and the `_into` functions have different contracts.

`forge --version` prints the version, the commit and the toolchain. See also [Reporting an issue](https://iainchesworthlabs.github.io/iclforge/threat-model/#reporting-an-issue).

We try to answer a new report in 7 days. After we confirm the problem, we agree with you on a date to make it public.
