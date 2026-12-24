# Firmware update trust anchor

`trust.pem` is the public certificate of the CA that signs the firmware, "Iain Chesworth Labs Firmware CA". A Hearth board from this repository trusts only this certificate for signed update indexes. The signing tool also compares the signatures from CI with it.

The certificate is public. Do not put a key, a PFX file, a password or a code in this directory.

| | |
|---|---|
| Subject | `CN=Iain Chesworth Labs Firmware CA, O=Iain Chesworth Labs` |
| Issued by | The local Intermediate CA of the owner (`intermediate-ca.90-highett-road.com`) |
| Key | RSA 3072; the issuer signed it with sha512WithRSAEncryption |
| Valid | 2026-10-25 to 2034-10-23 |
| Constraints | `CA:TRUE`, path length 0 (it can sign leaves, but no other CA); key usage `keyCertSign` and `cRLSign` |
| SHA-256 fingerprint | `45:0D:81:C7:C4:D7:04:FD:0E:A1:68:1F:AB:94:3A:25:65:D4:0E:17:60:D0:B4:1A:1B:2F:77:09:CA:98:0E:0E` |

To compare the file with that fingerprint:

```bash
openssl x509 -in firmware/keys/trust.pem -noout -subject -issuer -dates -fingerprint -sha256 \
    -ext basicConstraints,keyUsage
```

A board does not examine the dates of this certificate, so boards continue to operate after 2034. But a leaf certificate cannot be valid for longer than its CA.

This CA signs the two leaf certificates `Hearth Firmware Stable` and `Hearth Firmware Beta`. A change to `trust.pem` changes what new builds trust, so review it carefully.
