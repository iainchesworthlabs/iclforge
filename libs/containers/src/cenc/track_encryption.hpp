#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "cenc/sample_cipher.hpp"
#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"

// What the boxes of an ISO base media file say about how each sample of a protected track is
// encrypted, and the decryption of the samples with an operator's keys. The box walkers of the MP4
// and IAMF readers hand it the bodies of the boxes; it does no reading of its own.
//
// Where a sample's parameters come from, the later of these winning:
//   'tenc' of the sample entry that 'stsc', 'tfhd' or 'trex' names (EntryEncryption);
//   a 'seig' sample group ('sgpd' and 'sbgp', of the movie or of one fragment), which is how a
//   file marks a clear lead-in or changes its key;
//   the auxiliary information of the sample: its IV and its subsample map, from 'senc' or from
//   the bytes that 'saiz' and 'saio' point at.

namespace iclforge::inline v1::containers::detail::cenc {

using KeyId = std::array<std::uint8_t, 16>;

enum class Status : std::uint8_t {
    kOk,
    kMalformed,    // the boxes contradict each other or the samples
    kUnsupported,  // a version or a feature of the protection that is not read
    kLimit,        // more auxiliary information than a track is allowed
    kMissingKey,   // no key was given for last_key_id()
};

// What 'tenc' or a 'seig' entry says of the samples it covers.
struct SampleParams {
    bool is_protected = false;
    // False for a field this does not know how to act on, such as several keys in one sample. It
    // matters only when a sample uses these parameters.
    bool readable = true;
    std::uint8_t iv_bytes = 0;  // of each sample's own IV: 0 (the constant one), 8 or 16
    std::uint8_t crypt_blocks = 0;
    std::uint8_t skip_blocks = 0;
    KeyId key_id{};
    base::crypto::AesBlock constant_iv{};

    auto operator<=>(const SampleParams&) const = default;
};

// The body of a 'tenc' (after the box header), and of one 'seig' entry of an 'sgpd'. A body that
// is too short gives parameters that are not readable.
[[nodiscard]] SampleParams read_tenc(std::span<const std::byte> body);
[[nodiscard]] SampleParams read_seig(std::span<const std::byte> body);

// One sample entry of 'stsd'.
struct EntryEncryption {
    bool is_protected = false;  // 'enca'
    Scheme scheme = Scheme::kUnknown;
    SampleParams defaults;
};

// The protection boxes of one track or of one track fragment, taken as they arrive.
struct ScopeBoxes {
    struct GroupRun {
        std::uint32_t samples = 0;
        std::uint32_t index = 0;
    };

    std::vector<std::byte> senc;
    bool has_senc = false;
    bool senc_is_piff = false;
    std::vector<std::uint8_t> saiz_sizes;
    std::uint32_t saiz_count = 0;
    std::uint8_t saiz_default = 0;
    bool has_saiz = false;
    std::vector<std::uint64_t> saio_offsets;
    bool has_saio = false;
    std::vector<SampleParams> groups;
    std::uint32_t default_group = 0;
    std::vector<GroupRun> runs;
    Status status = Status::kOk;

    // Whether take() has a use for a box of this type.
    [[nodiscard]] static bool wants(std::uint32_t type);
    void take(std::uint32_t type, std::span<const std::byte> body);

   private:
    void take_senc(std::span<const std::byte> body);
    void take_saiz(std::span<const std::byte> body);
    void take_saio(std::span<const std::byte> body);
    void take_sgpd(std::span<const std::byte> body);
    void take_sbgp(std::span<const std::byte> body);
    void fail(Status why);
};

class TrackDecryptor {
   public:
    // A range of the file that holds auxiliary information, wanted before the samples whose
    // records use it can be decrypted.
    struct Fetch {
        std::uint64_t offset = 0;
        std::size_t bytes = 0;
        std::size_t store_at = 0;
    };

    // The samples of one scope. `entries` holds each sample's sample_description_index (from 1),
    // `run_starts` the index in the scope at which each chunk or 'trun' starts, and `base` what an
    // 'saio' offset counts from.
    struct ScopeSamples {
        std::span<const std::uint32_t> entries;
        std::span<const std::size_t> run_starts;
        std::uint64_t base = 0;
    };

    TrackDecryptor(std::shared_ptr<const base::crypto::DecryptionKeys> keys,
                   std::vector<EntryEncryption> entries);

    // Reads the boxes of the whole track. Its groups stay in force for the fragments after it.
    [[nodiscard]] Status add_track(ScopeBoxes boxes, const ScopeSamples& samples,
                                   std::span<std::uint32_t> records);
    [[nodiscard]] Status add_fragment(const ScopeBoxes& boxes, const ScopeSamples& samples,
                                      std::span<std::uint32_t> records);

    // The record given to a sample: 0 for one that is clear.
    static constexpr std::uint32_t kClear = 0;

    // The next range to fetch, or nothing. fetched() takes its bytes.
    [[nodiscard]] const Fetch* next_fetch() const;
    void fetched(std::span<const std::byte> bytes);
    // Whether everything this record needs has been fetched.
    [[nodiscard]] bool ready(std::uint32_t record) const;

    // Decrypts a sample in place.
    [[nodiscard]] Status decrypt(std::uint32_t record, std::span<std::byte> sample);
    // The key ID of the last sample that decrypt() was given.
    [[nodiscard]] const KeyId& last_key_id() const { return last_key_id_; }
    // How many samples with the same parameters came before the one decrypt() was given last. The
    // first ones are those to look at to see whether the key is the right one.
    [[nodiscard]] std::uint32_t place_in_its_key() const { return place_in_its_key_; }

   private:
    struct Parameters {
        Scheme scheme = Scheme::kUnknown;
        SampleParams params;
        const base::crypto::Aes128* key = nullptr;
        std::uint32_t used = 0;
    };
    struct Record {
        std::size_t store_at = 0;
        std::uint32_t bytes = 0;
        std::uint32_t parameters = 0;
    };

    [[nodiscard]] Status resolve(const ScopeBoxes& boxes, const ScopeSamples& samples,
                                 std::span<std::uint32_t> records);
    [[nodiscard]] const SampleParams* group_of(const ScopeBoxes& boxes, std::uint32_t index) const;
    [[nodiscard]] std::uint32_t parameters_for(Scheme scheme, const SampleParams& params);

    std::shared_ptr<const base::crypto::DecryptionKeys> keys_;
    std::vector<EntryEncryption> entries_;
    std::vector<SampleParams> track_groups_;
    std::uint32_t track_default_group_ = 0;
    std::vector<Parameters> parameters_;
    std::map<std::pair<Scheme, SampleParams>, std::uint32_t> known_parameters_;
    std::vector<Record> records_;
    std::vector<std::byte> store_;
    std::vector<Fetch> fetches_;
    std::size_t next_fetch_ = 0;
    KeyId last_key_id_{};
    std::uint32_t place_in_its_key_ = 0;
};

}  // namespace iclforge::containers::detail::cenc
