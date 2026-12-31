#pragma once

#include <cstddef>
#include <functional>
#include <span>
#include <vector>

#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"

// HLS SAMPLE-AES for AC-3 and E-AC-3 in a transport stream, from Apple's "MPEG-2 Stream Encryption
// Format for HTTP Live Streaming" (sections 2.3 and 2.4). AES-128 in CBC mode over each syncframe:
// its first 16 bytes are clear, then whole blocks are encrypted, and what does not fill a block at
// the end is clear. The chain starts again from the IV at each AC-3 frame, and at each E-AC-3 audio
// frame, which can be several syncframes: the substreams, and the blocks up to 1536 samples.

namespace iclforge::inline v1::containers::mpegts::detail {

class SampleAesDecryptor {
   public:
    using PayloadFn = std::function<void(std::span<const std::byte>)>;

    explicit SampleAesDecryptor(const base::crypto::DecryptionKeys::SampleAes& keys);

    // Takes one PES payload, and gives out the whole syncframes that it completes, decrypted. A
    // syncframe may go on in the next payload.
    void payload(std::span<const std::byte> bytes, const PayloadFn& on_payload);
    // Gives out what is left when the stream ends: the start of a frame that was cut off.
    void finish(const PayloadFn& on_payload);

    // Whether the frames so far say that the key or the IV is wrong. The first bytes of a frame
    // are clear, so its CRC is what shows this, and of the frames that a chain goes through, the
    // first one is judged: a wrong IV spoils no other. True once kFramesToJudge of them in a row
    // fail, or, with `at_end`, when some failed and none passed. Nothing is given out before one
    // passes.
    [[nodiscard]] bool wrong_key(bool at_end) const;

   private:
    void give_out(std::span<const std::byte> frames, const PayloadFn& on_payload);
    // Decrypts the frame of `size` bytes at the start of `bytes`, or as much of it as there is.
    void decrypt(std::span<std::byte> bytes, std::size_t size);

    base::crypto::DecryptionKeys::SampleAes keys_;
    base::crypto::AesBlock chain_;
    std::vector<std::byte> pending_;
    // The first frames, until one of them shows that the key and the IV are right.
    std::vector<std::byte> held_;
    // The audio blocks of the audio frame so far, of independent substream 0.
    int blocks_ = 0;
    // The payloads up to one that starts with a syncword are passed over: no frame to hold on to.
    bool lost_ = true;
    int failures_in_a_row_ = 0;
    bool passed_ = false;
};

}  // namespace iclforge::containers::mpegts::detail
