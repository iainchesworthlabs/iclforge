# Protected files

The audio in some files is encrypted. The project can read them **if you already have the keys and supply them**. The result is the clear stream, as before the encryption.

This is not a client for a DRM system:

- It does not speak to a licence server.
- It does not look for a key in a file, a player or a device.
- It does not read a file without the correct key, and it does not go around a protection.

You are responsible for the keys, and for the right to use them. This page is about content keys. To *sign* a stream, see [Object signing](object-signing.md).

## What it can read

| Protection | Files | What you supply |
|---|---|---|
| Common Encryption (ISO/IEC 23001-7): `cenc`, `cbc1`, `cens`, `cbcs` | MP4 and fragmented MP4, with AC-3, E-AC-3, AC-4, TrueHD, MLP or IAMF | A key for each key ID |
| WebM encryption (AES-128 in counter mode) | Matroska and WebM | A key for each key ID |
| HLS SAMPLE-AES for AC-3 and E-AC-3 | MPEG transport stream | One key and its initialisation vector (IV) |
| DVB-CISSA version 1 (ETSI TS 103 127), in the packets or in the PES | MPEG transport stream | One key, or an even and an odd key |

A track can have a clear start, and can change its key. The library reads this if you supply all the keys.

It cannot read these:

- **DVB-CSA.** Its definition is not public.
- **HLS with `METHOD=AES-128`.** The full segment is encrypted, and only the playlist tells how. Decrypt the segments first, for example with `openssl`.
- **A transport stream with conditional access.** Its control words change after some seconds, and you can supply only one pair.

The C API and the Rust and JavaScript packages take coded audio, and not container files. If you use one of them, decrypt the audio before you give it to them.

No part of the project encrypts a file.

## The list of keys

Write the keys in a text file, with one key on each line. All the values are hexadecimal, and a key has 32 digits.

```text
# <key ID>:<key>  for Common Encryption and WebM. The key ID can have the hyphens of a UUID.
a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeeff

# sample-aes:<key>:<IV>  for HLS SAMPLE-AES. The IV is in the playlist.
sample-aes:00112233445566778899aabbccddeeff:0102030405060708090a0b0c0d0e0f10

# cissa:<key>  for DVB-CISSA with one key, or cissa-even: and cissa-odd: for two.
cissa:00112233445566778899aabbccddeeff
```

A space, a comma or a semicolon can also divide the keys. A `#` starts a comment. One file can have the keys for many programmes, because the reader selects a key by its key ID.

To find the key ID of an MP4 or WebM file, run `forge probe` or `forge demux` without a key. The error tells you the track, the scheme and the key ID.

## How to supply the keys

| Where | How |
|---|---|
| `forge` | `decryption-keys=<file>`, for each command that reads a container |
| Forge (the window) | **Settings > Files and runs > Decryption keys** |
| Hearth | **Settings > Playback > Decryption keys** |
| All three | The environment variable `ICLFORGE_DECRYPTION_KEYS_FILE` (a path) or `ICLFORGE_DECRYPTION_KEYS` (the list) |
| C++ | `ReadOptions::keys` of the readers ([Muxing and sinks](../library/muxing-and-sinks.md#keys-for-protected-tracks)) |
| Python | `iclforge.containers.demux_mp4(file, keys=text)`, and the other `demux_` functions ([Python API](../library/python-api.md)) |

```bash
forge probe film.mp4 decryption-keys=keys.txt
forge decode film.mp4 film.wav decryption-keys=keys.txt
forge demux film.mp4 film.ec3 decryption-keys=keys.txt
```

`forge` uses the environment only if you do not give `decryption-keys=`. In the two windows, a file that you select replaces the environment.

You can also put one key on the command line with `decryption-key=<key ID>:<key>`, and repeat it.

!!! warning "A command line is not secret"
    Other users of the computer can see the arguments of a program while it runs. The shell also keeps them in its history. Use a file, and give only yourself the permission to read it (`chmod 600 keys.txt`).

## If a key is absent or incorrect

The reader refuses the track and gives no audio:

| Message | Meaning |
|---|---|
| `no decryption key was given` | There are no keys |
| `no decryption key was given for key ID …` | There are keys, but not for this key ID |
| `the decryption key given for key ID … is not the right one` | The decrypted data is not audio of the type that the file declares |
| `this protection is not supported` | The library cannot undo this protection with a key |

The encryption itself has no check of the key. Thus the reader examines the start of the decrypted frames, for example the sync word or the lengths. For SAMPLE-AES, it calculates the CRC.

Some files leave the start of each frame clear, or have a codec with no known start (Opus in WebM). Then the reader cannot find an incorrect key, and only a decoder can. `forge probe` shows if the decrypted stream is correct.

## What happens to the keys

- A key is never in a message, a report, a log, a project file or an output file. If a line of the list is incorrect, the error gives the number of the line only.
- Forge and Hearth keep the **path** of the file for the next start, and not the keys. Their diagnostics do not contain the path.
- The library writes zeros into the memory of a key before it releases that memory.
- **The output is not protected.** `demux`, `decode` and the other commands write a clear file.

## What we tested

Shaka Packager, GPAC and FFmpeg encrypted the test files, or read the files that we encrypted. For DVB-CISSA, the reference is the set of test vectors in Annex B of ETSI TS 103 127. [Validation](../verification.md#protected-files) has the details. The [record of our interpretations](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md#common-encryption) tells where these programs do not agree.
