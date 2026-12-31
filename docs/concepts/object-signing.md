# Object signing (the EMDF protection tag)

An Atmos stream from this encoder is a correct Atmos stream in E-AC-3. All decoders play the bed, and the JOC and OAMD data follows the specification. But a **decoder with a Dolby licence** does one more check before it plays the objects. It examines a keyed tag in the *protection* field of the EMDF container. Without a correct tag, it plays the 5.1 bed and not the objects ([Atmos & JOC](atmos-joc.md#two-limitations)).

`iclforge::ac3::signing` calculates a tag for that field.

## The library has no key — you provide it

This is the most important fact on this page:

> **`iclforge::ac3::signing` contains no key, and never will. Each user of the library supplies their own key when the program runs. This includes the tools of this project.** The library cannot sign until *you* give it a key.

This is our decision, and not a missing function. The library contains no key, does not read one during the build, and cannot calculate one. It has only the *method*:

| Part | Source | In the library? |
|---|---|---|
| **HMAC-SHA-256** | FIPS 180-4 and RFC 2104, which are public standards | Yes, in `libs/base/src/crypto/`, without other libraries |
| **The data in the tag,** and the position of the tag | The public layout of the container (`libs/objects/src/emdf.cpp`, the E-AC-3 syntax, TS 103 420) | Yes, in `libs/ac3/src/signing/emdf_atmos_signer.cpp` |
| **The key** | You. A licensed tool (DEE) gets its key through iLok. | **No, never** |

If the key does not agree with that of a decoder, the check in that decoder fails, as for a stream without a signature. You are responsible for a key that a licensed decoder accepts, and for the right to use it.

!!! note "The tag construction, precisely"
    `tag = HMAC-SHA-256(key, A ‖ B)`, cut to the width of the primary protection field.

    - **A** is the bitstream of the frame without the framing, metadata, skip and CRC parts. The remainder is packed, with padding to a word of 16 bits.
    - **B** is the contents of the EMDF container, with zeros in the bits of the tag.

    The library writes the tag into `protection_bits_primary`, and calculates `crc2` again. It does not change a frame without an object container.

## Verifying a tag this signer wrote

`verify_atmos_frame` and `verify_atmos_stream` calculate the tag again and compare it with `protection_bits_primary`. They change nothing. Use them for tests, to find changes in your own signed files, and for the quality control of a delivery.

**They do not tell you if a Dolby decoder accepts the stream.** Only that decoder can make this decision, and this library does not know its check ([What this is not](#what-this-is-not)).

`verify_atmos_frame` returns one of three results:

| `VerifyResult` | Meaning |
|---|---|
| `kNoContainer` | The frame has no EMDF object container, and there is nothing to verify |
| `kValid` | There is a container, and the tag agrees with your key |
| `kMismatch` | There is a container, and the tag does **not** agree with your key |

`verify_atmos_stream` examines each syncframe, and returns a `VerifySummary` with the three numbers (`valid`, `mismatch`, `no_container`).

**The container must be all of the object data.** The tag does not include the skip fields. Thus more data in the skip field of a different block, or after the container, is outside the tag. The encoder of this project writes only one container. A frame with more data is a `kMismatch`, also if its tag is correct. A container without a primary protection field is also a `kMismatch` (Table H.2.5 reserves that value).

### Several keys: the keyring

You can have more than one key, for example one for each show, year or customer. `verify_atmos_stream_any` and `verify_atmos_frame_any` take a list. A frame is correct if **one** of the keys gives its tag. The signature is for each frame. Thus you can verify a stream with parts that have different keys.

```cpp
const std::vector<iclforge::base::crypto::SigningKey> ring{key_2025, key_2026};
const auto summary = iclforge::ac3::signing::verify_atmos_stream_any(stream, ring);
// summary.totals.valid / .mismatch / .no_container, and summary.per_key[i]:
// how many frames key i accepted (the first accepting key is credited).
```

All the keys in the list are yours. If the list has no key, or only empty ones, each frame with a container is a mismatch.

## Using the library (any consumer)

A program that links `iclforge::ac3` gets a signer without a key. You use the key type, and the functions to sign and to verify:

```cpp
#include "iclforge/base/crypto/signing_key.hpp"
#include "iclforge/ac3/signing/emdf_atmos_signer.hpp"

// You own the bytes. There is no default, no built-in, no fallback key.
iclforge::base::crypto::SigningKey key{ my_32_key_bytes };          // or:
auto loaded = iclforge::base::crypto::load_signing_key("/path/key"); // file/env resolver

// Sign a whole E-AC-3 elementary stream in place; returns the frames signed.
int n = iclforge::ac3::signing::sign_atmos_stream(stream, key);

// Check it back, without modifying the stream.
iclforge::ac3::signing::VerifySummary v = iclforge::ac3::signing::verify_atmos_stream(stream, key);
// v.valid == n, v.mismatch == 0, assuming `stream` and `key` are unchanged.
```

Full program: [`examples/object_signing.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/object_signing.cpp). It encodes an Atmos stream with two objects and signs it. For the other functions, refer to [Object signing](../library/signing.md) in the library section.

- `SigningKey` contains the key, and **sets it to zero when it is destroyed**. The library never saves it.
- An empty `SigningKey` (the default) signs nothing. `sign_atmos_stream` returns 0 and does not change the stream.
- `load_signing_key()` reads a key from a path, then from `ICLFORGE_SIGNING_KEY_FILE`, then from `ICLFORGE_SIGNING_KEY`. You can also make a `SigningKey` directly from your bytes.

**The format of the key** is base64, a list of `0xHH` bytes, or the bytes as they are. `decode_signing_key()` tries them in this sequence:

- **Base64** is necessary for a GitHub secret, which can contain only text.
- **A list** such as `0x56, 0x6c, 0xef` is the format that a disassembler writes.
- **Hexadecimal text without `0x`** is not a format, because it is also correct base64.
- **An incorrect list is an error.** If the text has only the characters of a list, but the library cannot read it, the library refuses it. If not, an incomplete copy would become an incorrect key. The stream would then be correct for this library and not for a real decoder.

Thus the same base64 text is correct as a CI secret, in `ICLFORGE_SIGNING_KEY`, and in a `signing-key=` file.

The next section shows how the applications in this repository get their key.

## How this project supplies its key

### Desktop CLI

`forge` signs only if you **ask for it and supply a key**:

```bash
forge atmos out.ec3 8 448 4 6 objects sign-objects signing-key=/path/to/atmos.key
```

- `sign-objects` turns signing on.
- `signing-key=<path>` is the file with the key. A path is better than the key itself, because it does not show the key in `ps` or in the shell history.
- As an alternative, set `ICLFORGE_SIGNING_KEY_FILE` (a path) or `ICLFORGE_SIGNING_KEY` (the key as text).

With `sign-objects` and no key, the command stops with an error. Without `sign-objects`, the container has no signature. A decoder that examines the tag can then refuse the stream. The receiver in the [Raspberry Pi test](../platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver) played the bed. If you do not sign, `mode bed51` is usually better. It writes no container, and all decoders play it as 5.1 ([Metadata options](../forge/cli/metadata-options.md)).

**`verify-objects`** is an option of `decode` and `monitor`, and examines the tag:

```bash
forge decode signed.ec3 out.wav verify-objects signing-key=/path/to/atmos.key
```

- It is off by default. Without it, `forge` plays a signed stream as it plays any other. `Eac3Decoder` knows nothing about signatures.
- It examines each frame and shows the result (`N valid, M mismatched, K unsigned`). If one tag is not correct, the command stops with an error. It never decodes only some of the frames.
- Without a key, the command stops with an error.
- A frame without an object container is unsigned, and not a mismatch.
- **You can give `signing-key=` more than once.** A frame is correct with any of the keys, and the result shows the number of frames for each. If you give a path, `forge` does not read the environment variables. `sign-objects` accepts only one key.

**`gate-objects`** does what a licensed receiver does:

```bash
forge decode show.ec3 out.wav gate-objects signing-key=/keys/2025.key signing-key=/keys/2026.key
```

- It decodes the objects of a frame with a correct tag. For all other frames, it decodes the 5.1 **bed** and continues.
- The decision is for each syncframe. Thus a stream can start with objects and continue as a bed.
- It **removes** the object data of a frame that is not correct, as `strip_objects` does. The audio of the bed does not change, and there is no new encode. Any decoder can play the result.
- **If it cannot verify or remove the object data of a frame, the command stops with an error.** A stream without object data is not an error.
- You cannot use it together with `verify-objects`.
- It needs a key, and does not accept AC-4.

### Shield app (on-device signing)

The Shield application signs each frame on the device. Thus its key is in the APK, as `app/src/main/assets/signing.key`. Git **ignores this file, and you must never commit it**. The application reads it with `decode_signing_key()`:

- **In CI,** `ci.yml` and `release.yml` give the secret `ATMOS_SIGNING_KEY` to the `build-android` job. The job writes it into the file before the Gradle build. Thus **each** build signs if the secret is there, also a debug build. Without the secret, or in a PR from a fork, the application does not sign.
- **On your computer,** put your own `signing.key` (base64 or bytes) into `app/src/main/assets/` before the build.

If the key is there, the application writes the object container and signs it. If not, it writes a stream like `bed51`, which each receiver can play.

!!! warning "A signed APK contains the key"
    The key is **in** each APK of a build that signs. This includes the debug APK that CI makes for each push. Any person with the APK can get the key from it. Install it only on your own device, and never give it to other people. Refer to [Android](../platforms/android.md).

## Sibling: TrueHD Evolution

TrueHD has its object metadata in an **evolution frame**, in the extra data of an access unit (TH spec §15.4, §16.1). That frame has a field `evo_protection()`, with the same structure as the EMDF field. `iclforge::truehd::signing` (`libs/truehd/include/iclforge/truehd/signing/evolution_signer.hpp`) has the same functions as those for E-AC-3. A TrueHD stream with only a bed needs no evolution frame.

```
tag = HMAC-SHA-256( key, M ) [ : Np / 8 ]
```

`Np` is the width of the primary protection field: 1, 4 or 16 bytes. **`M` is the full access unit,** with zeros in only these parts:

- the primary and secondary protection fields
- the fill after the frame in the evolution payload
- the padding between the payload and its parity byte
- the parity byte.

Thus the tag includes all the other data. This is the header of the unit, `input_timing`, the substream directory, the major sync, the audio and the object metadata. A change to one of these makes the tag incorrect. After it writes the tag, the signer calculates the parity byte again (TH spec §16.4). **No length changes,** and thus the signed stream has the same size.

- **Sign after the last change.** If you use `forge metadata` with a new channel meaning and `sign-objects`, it changes the stream first and then signs. If you change a signed stream and do not sign it again, the tags are not correct, and `forge` tells you.
- **Only one container.** The fill and the padding are not in the tag. Thus the library signs and accepts a frame only if the extra data has nothing else. **The signer refuses** a different frame, and changes nothing. It also refuses an empty key, a unit without a frame, and a primary length code of 0.
- **No signature for the full stream.** If you cut or join a stream between units, all the tags stay correct. No TrueHD stream has a signature for the full stream (TH spec §16.3.3), and we do not plan one.

**This method is from this project.** Its data is the same as the data that the tags of the Dolby tools include, as far as we can see. The algorithm and the key of those tags are not public, and we do not search for them. The method here is HMAC and SHA-256 with **your** key, from the same options and environment variables as for E-AC-3. It cannot make a tag that a licensed decoder accepts. `kValid` tells you only that the tag agrees with your key.

**What a licensed Dolby decoder does with it.** It has other keys. Thus this tag is incorrect for it, as in a stream without a signature. If the Atmos flag is set in the major sync, the decoder enforces the tag:

- After **two incorrect evolution frames in sequence**, it stops the output about one access unit early for each report.
- It accepts one incorrect frame, and a correct frame starts the count again.
- A stream with few or no evolution frames has no such effect.

The part of the bed that it plays is correct, bit for bit. You can sign the stream for the checks of this library, leave it without a signature, or use `gate-objects`. `gate-objects` removes the object data of each unit with an incorrect tag. No incorrect frame then remains, and the full bed plays.

**How strong the tag is.** All the streams that we examined have a field of one byte. With one byte, an incorrect key gives the correct tag in about one of 256 units (2 of 63 in one real stream). Thus the tag finds changes and errors, but is not a proof of the source. The signer uses the field that is in the unit, and does not change its width.

| | Function (`iclforge::truehd::signing`) | `forge` |
|---|---|---|
| Sign | `sign_evolution_unit`, `sign_evolution_stream` | `metadata <in> <out> sign-objects signing-key=<path>`, alone or with the new channel meaning |
| Is there a tag? (no key) | `has_evolution_tag`, `count_evolution_tags` | `probe`: `protection tag present in N/M frame(s)`, and `truehd.evolution.protection.tagged_frames` in the JSON |
| Verify | `verify_evolution_unit`, `verify_evolution_stream` (`kNoContainer`, `kValid`, `kMismatch`) | `decode <in.thd> <out.wav> verify-objects signing-key=<path>`. A mismatch stops the command. |
| More than one key | `verify_evolution_unit_any`, `verify_evolution_stream_any` | Give `signing-key=` more than once |
| As a licensed receiver | `gate_evolution_stream` | `decode ... gate-objects signing-key=<path>` |

**`gate_evolution_stream`** makes a decision for each access unit. It copies a unit with a correct tag. In all other units, it replaces the extra data with padding (TH spec §16.2). The audio and the length do not change, and the bed decodes to the same bits.

- Without metadata, the object channels (substream 3) have no positions. Thus `gate-objects` refuses `truehd-presentation=all` if it removed data. The other presentations use the substreams 0 to 2.
- Bytes that are not an access unit are an error.
- You cannot use `verify-objects` and `gate-objects` together. Without the two, the decoder reads no tag.

The structure of the container is an open question (`kEmdf` or `kSpec36`, ERRATA question 23). The tag is the same for the two, and each function has the structure as its last argument (`kEmdf` by default). `tools/references/truehd_evolution_signing.py` is an independent version in Python, and writes the same bytes (`libs/truehd/tests/signing/test_evolution_signer.cpp`).

## Sibling: AC-4

AC-4 objects have no EMDF tag in this project. The encoder writes its EMDF containers without protection bytes (`libs/ac4/ERRATA.md`), and the decoder needs no key ([AC-4](ac4.md)).

AC-4 has a different signature, which is for the full stream. It is **one** ECDSA P-256 signature of the SHA-256 of all the bytes before it. You make it with your own private key and X.509 certificate chain. It is after the last sync frame of a raw `.ac4` file, and the frames do not change.

- **It is optional.** Nothing signs or examines a stream without `ac4-sign`, `sign-content` (or **Sign the stream with your own key** in the Forge window), `ac4-verify`, `verify-content` or `check-content`. The exception is the [QC dialog](../forge/gui/qc.md#content-signature) of the Forge window, which shows the result for each raw `.ac4` file. `forge` refuses a key, chain or trust option without one of these.
- **The key and the chain are yours** (`content-key=`, `content-chain=`, or `ICLFORGE_CONTENT_KEY_FILE`, `ICLFORGE_CONTENT_KEY` and `ICLFORGE_CONTENT_CHAIN_FILE`). The library reads them when it runs, and never saves them. It contains no key, certificate or fingerprint.
- **There are two modes.** `verify-content` refuses a stream if the signature, the chain or the anchor is not correct. `check-content` shows the result and continues.
- **You must tell it what you trust,** with `trust-anchor=`, `pin=` or `trust-key=`. Without this, the result is `chain unanchored`. The file agrees with its own signature, but you do not know who made it. `ac4-verify` then returns 6, and `decode` returns 2, unless you use `unanchored-ok`.
- **The time for the certificates** is in `verify-time=`. The default is the present time, and for `check-content` the date of the signature.
- **The signer information** has the publisher, the product and the platform (CS spec v2.6 section 5.3). The publisher UUID is not in the certificate. Use `expect-publisher-uuid=` for the accounts that you accept. `verify-content` refuses a missing UUID, and one that is not in that list.
- **Only a raw `.ac4` stream** can have a signature. `forge` refuses MP4 (section 8.3.2).
- **Your signature is not that of Dolby.** It shows that a person with your key signed the stream, and that no byte changed after that. It does **not** connect to the root of Dolby or PACE, and this project has no key, certificate or fingerprint of the two. Thus a licensed Dolby decoder that looks for such a signature does not accept it.
- **It does not encrypt or prevent copies.** A person can remove the signature, and the stream plays as before. The result is then `no-signature`.
- **Keep the private key safe,** as you do with a key for code signing. The library clears its copies. But you must protect the file, the environment of the process and the core dumps.

For the functions, refer to [Signing](../library/signing.md#ac-4-content-signing). `libs/ac4/ERRATA.md` has the measurements of a real signature and the open questions.

## Decode modes

There are three modes to decode a stream with objects:

| Mode | Purpose | Use |
|---|---|---|
| **Unchecked** (default) | Plays the objects and does not examine the tag | Neither of the two options |
| **Verify** | Quality control with one or more keys. A mismatch **stops** the command. | `verify-objects` with `signing-key=`, `verify_atmos_stream_any` (TrueHD: `verify_evolution_stream_any`) |
| **Licensed** | As a receiver: a correct tag gives the objects, and all others give **only the bed** | `gate-objects` with `signing-key=`, `gate_atmos_stream` (TrueHD: `gate_evolution_stream`) |

`sign-objects` always uses one key, and all the keys are yours.

No mode makes a Dolby decoder accept a stream. That decoder uses its own key and method, which this project does not have and will not supply. A stream that you sign here plays as objects there only if you supply that key, and have the right to use it. We know this limit and accept it.

## What this is not

- **It is not content protection.** The word "protection" in the EMDF field is the name of a tag. The tag encrypts nothing, and has no relation to Common Encryption (ISO/IEC 23001-7) or DRM. The EMDF `key_id` only selects a key for the tag. For a file with encrypted audio, see [Protected files](protected-files.md).
- **You do not get a key from us.** The library has only the method. You bring your key, and you are responsible for the right to use it.
- **It is not the algorithm of Dolby.** The method comes from the public layout of the container, and not from a licensed decoder.
- **`verify-objects` and `verify_atmos_stream` are not a test for a Dolby decoder.** They examine the tag of this library with your key. The result tells you nothing about a licensed decoder.
- **You do not need it to hear the movement of the objects.** `AtmosEncoder` always pans each object into the 5.1 bed, and all decoders play that. The tag lets a decoder that examines it play the objects as *separate sources with height* ([Atmos & JOC](atmos-joc.md)).
