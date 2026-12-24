# Object signing: `iclforge::ac3::signing`

A licensed decoder reads the `emdf_protection` field of the EMDF container before it plays the objects of a stream. If the tag in that field is not correct, the decoder can refuse the stream. This library calculates a keyed tag for that field. For the reasons and the limits, refer to [Object signing](../concepts/object-signing.md).

The tag shows that the data is authentic. It does not encrypt data, and it has no relation to Common Encryption or DRM.

- `iclforge/ac3/signing/emdf_atmos_signer.hpp` has the signer (a part of `iclforge::ac3`).
- `iclforge/base/crypto/signing_key.hpp` has the key (a part of `iclforge::base`).

Signing is an optional step after the encode. No encoder or decoder calls the signer, and the smallest archives do not contain it.

```cpp
const iclforge::base::crypto::SigningKey key{key_bytes};   // the operator's own, at runtime
const int signed_count = iclforge::ac3::signing::sign_atmos_stream(stream, key);
```

Full program: [`examples/object_signing.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/object_signing.cpp). It encodes an Atmos stream with two objects, and then signs it. Its key is only an example, and no decoder accepts it. You always supply your own key when the program runs, and no key is in the library.

## Signing

- `sign_atmos_stream` signs each syncframe that has an EMDF object container, in the same memory. It returns the number of signed frames, and does not change the others.
- `sign_atmos_frame` does this for one syncframe. It returns true if it signed the frame.

The signer is only for the Atmos streams of ICL Forge. These have one independent 5.1 substream, with exponent strategy and SNR for the full frame, and no coupling. It does not sign a different frame.

## Keys

`SigningKey` contains the bytes of the key, and sets them to zero when it is destroyed. `load_signing_key(explicit_path)` finds a key in this sequence, as the CLI does:

1. The path that you give.
2. The file in `$ICLFORGE_SIGNING_KEY_FILE`.
3. The key in `$ICLFORGE_SIGNING_KEY`.

It returns a `std::expected<SigningKey, KeyLoadError>`. `KeyLoadError::kind` is `kAbsent`, `kUnreadable`, `kMalformed` or `kEmpty`. If you do not want to sign, `kAbsent` is not an error.

`decode_signing_key` reads the contents of a key, and examines the formats in this sequence:

1. Base64, for example for a GitHub secret, which can contain only text.
2. A list of `0xHH` bytes, with commas or spaces between them.
3. The bytes as they are.

If the text looks like a list of `0xHH` bytes but is not correct, the function returns `std::nullopt`. Thus an incomplete list is an error, and does not become an incorrect key. Hexadecimal text without `0x` is not a format, because it is also correct base64.

## Verifying

- `has_authenticity_tag(frame)` tells you if a syncframe has a tag that is not zero. It needs no key, and does not examine the tag.
- `verify_atmos_frame(frame, key)` calculates the tag again and compares it. The result is `kNoContainer`, `kValid` or `kMismatch`.
- `verify_atmos_stream(stream, key)` does this for all the frames. The `VerifySummary` has the numbers `valid`, `mismatch` and `no_container`.

These functions do not change the stream. They are for a tag that this library made. Use them for tests and for the quality control of a delivery. They do not tell you if a licensed decoder accepts the stream, because that decoder has a different key and method.

A tag is only for its container. Thus a frame is `kValid` only if that container is all of its object data. These are `kMismatch`: more data in a different block, bytes after the container, and a container without a primary protection field.

## Several keys

`verify_atmos_frame_any(frame, keys)` and `verify_atmos_stream_any(stream, keys)` take a `std::span<const SigningKey>`. A frame is correct if one of the keys gives its tag.

- The function for a frame returns a `KeyringVerdict`, with the `result` and the `key_index` of the first correct key.
- The function for a stream returns a `KeyringSummary`. `totals` is a `VerifySummary`, and `per_key` has the number of frames for each key.
- The functions ignore an empty key. If no key remains, a frame with a container is a mismatch.

## The licensed gate

`gate_atmos_stream(stream, keys)` gives the stream that a licensed decoder plays. It copies each frame with a correct tag. From each other frame, it removes the object data, as `iclforge::ac3::io::strip_objects` does. Such a frame plays as its 5.1 bed, which does not change and is not encoded again.

The result is an `std::expected<GatedStream, io::StripError>`. `GatedStream` has the `bytes` and a `GateSummary` (`passed`, `gated`, `no_objects` and `per_key`).

```cpp
const std::vector<iclforge::base::crypto::SigningKey> ring{key_2025, key_2026};
const auto gated = iclforge::ac3::signing::gate_atmos_stream(stream, ring);
if (gated) {
    // decode gated->bytes with any decoder: objects where the tag was good, the bed elsewhere
}
```

- If the gate can neither verify nor remove the object data of a frame, the result is an error (`kUnsupportedFrame`, for example).
- A stream without object data does not change, and is not an error. An AC-3 syncframe cannot have object data.
- The gate reads the frames that this encoder writes. It refuses a DD+ JOC stream from a different encoder.

## In the CLI

`atmos`, `atmos-path`, `atmos-encode` and `atmos-cbi` accept `sign-objects` and `signing-key=<path>`. You can also use the two environment variables:

```bash
forge atmos-encode in.wav out.ec3 448 0 paths.json sign-objects signing-key=/path/to/key
```

`decode`, `monitor` and `spatial` accept one of these two options, but not the two together:

- `verify-objects` examines each frame, and stops the command if a tag is not correct.
- `gate-objects` plays the objects of the frames with a correct tag and the bed of the others.

You can give `signing-key=` more than once for these, and a frame is correct with any of the keys. `sign-objects` takes one key. `forge probe` tells you if a tag is present, without a key. No command signs an E-AC-3 stream after the encode.

These options are only for E-AC-3 and TrueHD ([TrueHD Evolution](../concepts/object-signing.md#sibling-truehd-evolution)). With AC-4, they are an error. AC-4 has a different signature, which the next section describes.

## AC-4 content signing

An AC-4 file has **one** ECDSA P-256 signature for the full stream. You make it with your own private key and X.509 certificate chain. It is after the last sync frame of a raw `.ac4` file. The frames do not change, and thus a signed file decodes as before. The encoder and the decoder do not use this code. It has two parts:

- `iclforge/base/crypto/content_signature.hpp` (`iclforge::base`) has the data of the signature and the signing itself. It knows no codec.
- `iclforge/ac4/io/content_signature.hpp` (`iclforge::ac4`) finds the signature in the file, and knows which bytes it is for.

```cpp
namespace crypto = iclforge::base::crypto;

auto key = crypto::load_content_key(key_path);                  // the operator's own, PEM or DER
auto credentials = crypto::make_credentials(std::move(*key), std::move(*chain));  // key matches leaf?
crypto::SignOptions options;
options.signed_date = crypto::format_iso8601_utc(now);          // "YYYY-MM-DDTHH:MM:SS", UTC, the time of signing
options.chain_policy.valid_at = now;                            // refuse an expired chain now
options.metadata.publisher_uuid = "3B9C1F52-7A4E-4D08-B6A1-2F0E9D7C5A84";   // your publisher account's UUID
options.metadata.publisher_name = "Example Publisher";          // CS spec v2.6 section 5.3
auto signed_stream = iclforge::ac4::sign_stream(stream, *credentials, options);

crypto::VerifyPolicy policy;
policy.trust_anchors = anchors;                                 // and/or policy.pins
policy.now = now;
const crypto::VerifyReport report = iclforge::ac4::verify_stream(*signed_stream, policy);
// report.verdict: kValid, kChecksChainUnanchored or kInvalid; report.checks says which check
```

Full program: [`examples/ac4_content_signature.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/ac4_content_signature.cpp). It reads the signature of a stream. With a key and a chain, it also signs a stream and does a check. The repository has no key or chain. Thus `ctest` runs it on a stream without a signature.

**Your key and chain.** `load_content_key` and `load_content_chain` read PEM (PKCS#8, SEC 1, certificates), DER, or base64 of these. The source is a path, or `ICLFORGE_CONTENT_KEY_FILE`, `ICLFORGE_CONTENT_KEY` and `ICLFORGE_CONTENT_CHAIN_FILE`. The key is never in an error or a log. The library has no key, certificate or fingerprint. Thus you must always tell it what you trust.

**The key in memory.** The library sets these to zero after use:

- `P256PrivateKey`, and the buffers for the file and the base64 data
- its own copy of `ICLFORGE_CONTENT_KEY`
- the intermediate values of each signature, such as the nonce.

The time and the memory access of the signing do not depend on the key. The library cannot clear data that it does not own. Examples are the environment of the process, the page cache, the swap file, a core dump, and your own copies. If the size of the source is not known, as for a pipe, copies can also remain. A key file is better than an environment variable, because `ps` and `/proc` show the environment.

**The three results.** `verify_stream` always returns a report with each check and a verdict:

| Verdict | Meaning |
|---|---|
| `kValid` | All the checks are correct, and the chain goes to a certificate in `trust_anchors`, a fingerprint in `pins`, or a trusted key. |
| `kChecksChainUnanchored` | All the checks are correct, but nothing that you trust is in the chain. You do not know who made the signature. |
| `kInvalid` | A check failed. The report has the first error, such as `DigestMismatch` or `SignatureInvalid`, and a sentence about it. |

The library first examines the structure, the versions and methods, the curve, the chain and the date. Then it examines the signature, the digest of the signer information, and the digest of the content. The signature comes before the digests, because they are only of value with a correct signature (CS spec v2.6 §6.1). A stream without a signature, or that is not AC-4, gives `BadOrMissingSignature`.

**Who signed (CS spec v2.6 §5.3).** `SignOptions::metadata` has the publisher (type, UUID and name), the product, the platform and the application. The signature includes them all.

- The nonce has 128 bytes from `std::random_device`, new for each signature. The library refuses a different length in `SignOptions::nonce`.
- `signed_date` is the time of the signature, from your clock.
- `publisher_uuid` is the UUID of your PACE publisher account. The library refuses text that is not a UUID. The UUID is not in the certificate. Thus a check must not look for it there.
- `check_publisher_uuid` compares it with the accounts in `VerifyPolicy::expected_publisher_uuids`.

The report shows this data, and `notes` tells you about problems with the nonce and the UUID. `VerifyPolicy::operator_metadata` sets the effect. With `kReport` (the default), the verdict does not change. With `kRequire`, an incorrect nonce, or a missing, incorrect or unknown UUID, makes the report invalid.

**Trust in a key.** If you do not have the certificate of the signer, use its public key in `VerifyPolicy::trust_keys`. In `forge`, this is `trust-key=<public key file>`. The file is a PEM `PUBLIC KEY` block, as `openssl pkey -pubout` writes it, or DER. All the other checks continue to apply, and the chain must be correct at the given time. `crypto::parse_p256_public_key` and `crypto::load_public_key_files` read the files.

**One word for the result.** `crypto::classify(report)` gives a `VerifyOutcome` from the first check that failed. `crypto::to_string(outcome)` gives a word for your script:

| Word | Meaning |
|---|---|
| `valid` | All the checks are correct, and you trust the signer. |
| `untrusted` | All the checks are correct, but nothing that you trust identifies the signer. |
| `no-signature` | The stream has no signature, or is not a raw AC-4 stream. |
| `unreadable` | There is a signature, but its structure, version or method is not known here. |
| `chain-rejected` | The certificates do not agree, are not valid at the given time, or do not let the signer sign content. The date of the signature can also be incorrect. |
| `signature-invalid` | The ECDSA signature does not agree with the key of the certificate. |
| `content-altered` | The signature is correct, but the stream changed. |
| `metadata-altered` | The signature is correct, but the signer information changed. |
| `refused-by-policy` | A check of `OperatorMetadata::kRequire` failed. |

**Time.** `TimeBasis` gives the time for the certificates:

| Value | The certificates must be valid at |
|---|---|
| `kNow` (the default, CS spec §6.1) | `policy.now` |
| `kSignedDate` | The date in the signature, which is only as good as the signer |
| `kInstant` | A time that you give |
| `kIgnore` | No time |

The library examines the chain from the anchor down. An expired certificate above the anchor has no effect, but the anchor itself must be valid. In one sample that we have, a CA certificate expired before the date of the signature, and `kNow` correctly refuses it (`libs/ac4/ERRATA.md`). There are three methods to accept such a chain:

- `kIgnore` (`verify-time=ignore`)
- `kInstant`, with a time before the certificate expired
- an anchor or a pin below the expired certificate.

`trust_keys` does not help here, because the library first examines the full chain.

**High-s signatures.** For one message, ECDSA permits `s` and also `n - s`, and the library accepts the two. Thus a person can change one correct signature into another. The digest identifies the content, and not the bytes of the signature.

**The position of the signature.** The library reads the sizes of the sync frames, and examines the bytes after the last one. They are a signature only if they start as one. `TrailerLocation::stray` counts other bytes, for example an ID3v2 tag or a damaged frame. `verify_stream` tells you the position. The functions that sign, remove or hash refuse such a stream.

**Limits:**

- Only raw `.ac4`. The specification has no signature for MP4 (CS spec v2.6 §8.3.2), and `sign_stream` refuses MP4 with `StreamSignatureErrorKind::kContainerNotSupported`.
- Only one signature, and a maximum of eight certificates.
- Only SHA-256 and P-256.
- No check for certificates that the issuer cancelled.

`libs/ac4/ERRATA.md` has the open questions.

### In the CLI

```bash
forge ac4-encode in.wav out.ac4 192 sign-content content-key=signer.key content-chain=chain.pem
forge ac4-sign in.ac4 signed.ac4 content-key=signer.key content-chain=chain.pem publisher-uuid=<your publisher UUID>
forge ac4-verify signed.ac4 trust-anchor=root.pem                  # exit 6 unless valid and anchored
forge decode signed.ac4 out.wav verify-content trust-anchor=root.pem   # refuses before it decodes
```

**To sign.** `ac4-encode`, `atmos-encode`, `atmos-adm` and `atmos-iab` (with `codec=ac4`) accept `sign-content`, and sign the completed file. Before the encode, they compare the key with the chain, and `signed-date=` with the certificates. Thus an incorrect key stops the command immediately. `ac4-sign` signs a file that you have. These options give the signer information:

- `publisher-uuid=` and `publisher-name=`
- `product-id=`, `product-name=` and `wrapper-name=`
- `os-name=`, `os-version=` and `os-description=`.

There is a warning if `publisher-uuid=` is missing, or if `signed-date=` is not near the time of the clock.

**To do a check.** `ac4-verify` and `decode` accept these options:

| Option | Effect |
|---|---|
| `verify-content` | Stops with an error unless the signature is correct, and you trust it, and the signer information is correct |
| `check-content` | Shows the result and continues |
| `unanchored-ok` | Accepts a chain without an anchor |
| `trust-anchor=`, `pin=`, `trust-key=` | What you trust. `pin=` is a SHA-1 or SHA-256 fingerprint. You can give `pin=` and `trust-key=` more than once. |
| `verify-time=now\|signed\|ignore\|<instant>` | The time for the certificates. The default is `now`, and the date of the signature for `check-content`. |
| `leaf-title=` | The title in the certificate. The default is `Code/Content Signer`, and `any` accepts all. |
| `expect-publisher-uuid=` | A publisher account that you accept. You can give it more than once. |

`forge probe` shows the signature without a key (`stream.content_signature` in the JSON, where `verified` is always false).

`forge` refuses an option that has no function with the command. It also refuses `sign-content` for MP4 and for E-AC-3.

**In a script.** The exit code is 6 for each failure of `ac4-verify`, and 2 for `decode verify-content`. For the cause, read the line `result: <word>`, for example `result: content-altered`:

```bash
forge ac4-verify signed.ac4 trust-key=signer.pub.pem verify-time=signed | grep -q '^  result: valid$'
```

To make the file for `trust-key=` from a private key, use `openssl pkey -in signer.key -pubout -out signer.pub.pem`.

### In the C API

`iclforge_ac4_sign_stream` and `iclforge_ac4_verify_stream` (`iclforge_c/iclforge.h`) do the same with data in memory. You give the key, the certificates, the anchors and the trusted key as buffers.

If the verification *ran*, `iclforge_ac4_verify_stream` returns `ICLFORGE_OK`. The result is in the `iclforge_ac4_signature_outcome_t`, with the words of the table above (`ICLFORGE_AC4_SIGNATURE_VALID`, `..._UNTRUSTED` and so on). Only `ICLFORGE_AC4_SIGNATURE_VALID` is correct. `iclforge_ac4_signature_outcome_name` gives the word. A library without AC-4 returns `ICLFORGE_ERROR_UNSUPPORTED`.

In C++, the same functions are `iclforge::ac4::sign_stream_with_key` and `verify_stream_with_trust`.

### What a bring-your-own-key signature is, and is not

It is your signature with your key, in the `pace-ccjf1` container that this page describes. It does **not** connect to the root of Dolby or PACE. A licensed Dolby decoder that looks for a signature from Dolby does not accept it as one. This project does not get, copy or imitate such a signature. For the risks, refer to [Object signing](../concepts/object-signing.md#sibling-ac-4).

### The seam for other codecs

The code in `iclforge::base::crypto` knows no codec. The TrueHD specification that we have describes the same `ContentSignature` container in its Evolution frame. But it does not confirm the field numbers and the bytes of the digest. If real streams agree, TrueHD needs only the code for the position and the bytes.

**This signature for TrueHD is not available.** There is a different one: a keyed tag in each evolution frame (`iclforge::truehd::signing`). It is a method of this project, with your own key. Use `forge metadata ... sign-objects`, and `decode` with `verify-objects` or `gate-objects`. Without these options, the decoder does not read it. Refer to [Object signing](../concepts/object-signing.md#sibling-truehd-evolution) and [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md).

## Provenance

The tag uses HMAC-SHA-256 (RFC 2104, FIPS 180-4). We selected the parts of the frame from the public layout of the container (`iclforge::emdf`, `ETSI TS 103 420`), with our own code. The key is not here. A licensed tool also gets its key separately, through iLok.

---

Refer also to:

- [Object signing](../concepts/object-signing.md), for the concept, and why no key is in the library
- [Spatial & Atmos objects](spatial-and-atmos.md), for the container
- [Header map](header-map.md).
