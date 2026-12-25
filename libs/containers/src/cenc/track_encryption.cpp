#include "cenc/track_encryption.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "cenc/sample_cipher.hpp"
#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"

namespace iclforge::containers::detail::cenc {

namespace {

[[nodiscard]] constexpr std::uint32_t fourcc(std::string_view name) {
    std::uint32_t value = 0;
    for (const char c : name) {
        value = (value << 8U) | static_cast<unsigned char>(c);
    }
    return value;
}

constexpr std::uint32_t kSenc = fourcc("senc");
constexpr std::uint32_t kSaiz = fourcc("saiz");
constexpr std::uint32_t kSaio = fourcc("saio");
constexpr std::uint32_t kSgpd = fourcc("sgpd");
constexpr std::uint32_t kSbgp = fourcc("sbgp");
constexpr std::uint32_t kCsgp = fourcc("csgp");
constexpr std::uint32_t kUuid = fourcc("uuid");
constexpr std::uint32_t kSeig = fourcc("seig");

// The usertype of the SampleEncryptionBox of Microsoft's PIFF, which has the layout of 'senc'.
constexpr std::array<std::uint8_t, 16> kPiffSenc{0xA2, 0x39, 0x4F, 0x52, 0x5A, 0x9B, 0x4F, 0x14,
                                                 0xA2, 0x44, 0x6C, 0x42, 0x7C, 0x64, 0x8D, 0xF4};

// The most auxiliary information that is held for one track. A file states sizes for samples it
// does not have, so what it holds does not bound them; an hour of audio needs under 5 MB.
constexpr std::size_t kMaxStoreBytes = std::size_t{256} << 20U;

// ISO/IEC 14496-12 section 8.9.4: a group index above this names a description of the fragment.
constexpr std::uint32_t kFragmentGroupBase = 0x10000;

[[nodiscard]] std::uint8_t u8(std::span<const std::byte> in, std::size_t at) {
    return std::to_integer<std::uint8_t>(in[at]);
}

[[nodiscard]] std::uint32_t u32(std::span<const std::byte> in, std::size_t at) {
    return (static_cast<std::uint32_t>(u8(in, at)) << 24U) |
           (static_cast<std::uint32_t>(u8(in, at + 1)) << 16U) |
           (static_cast<std::uint32_t>(u8(in, at + 2)) << 8U) | u8(in, at + 3);
}

[[nodiscard]] std::uint64_t u64(std::span<const std::byte> in, std::size_t at) {
    return (static_cast<std::uint64_t>(u32(in, at)) << 32U) | u32(in, at + 4);
}

// The fields that 'tenc' (after its version and flags) and a 'seig' entry share: a reserved byte, a
// byte with the pattern, isProtected, Per_Sample_IV_Size, the KID, and for a protected sample with
// no IV of its own the size of the constant IV and the IV.
constexpr std::size_t kParamsBytes = 20;

[[nodiscard]] SampleParams read_params(std::span<const std::byte> body, bool has_pattern) {
    SampleParams out;
    if (body.size() < kParamsBytes) {
        out.is_protected = true;
        out.readable = false;
        return out;
    }
    if (has_pattern) {
        out.crypt_blocks = static_cast<std::uint8_t>(u8(body, 1) >> 4U);
        out.skip_blocks = static_cast<std::uint8_t>(u8(body, 1) & 0x0FU);
    }
    out.is_protected = u8(body, 2) != 0;
    out.iv_bytes = u8(body, 3);
    for (std::size_t i = 0; i < out.key_id.size(); ++i) {
        out.key_id[i] = u8(body, 4 + i);
    }
    if (!out.is_protected) {
        return out;
    }
    // isProtected has the values 0 and 1, an IV has 8 or 16 bytes, and a pattern that encrypts no
    // block has no meaning.
    out.readable = u8(body, 2) == 1 &&
                   (out.iv_bytes == 0 || out.iv_bytes == 8 || out.iv_bytes == 16) &&
                   (out.crypt_blocks != 0 || out.skip_blocks == 0);
    if (out.iv_bytes == 0) {
        const std::size_t size = body.size() > kParamsBytes ? u8(body, kParamsBytes) : 0;
        if ((size != 8 && size != 16) || body.size() - kParamsBytes - 1 < size) {
            out.readable = false;
            return out;
        }
        std::copy_n(body.begin() + kParamsBytes + 1, size, out.constant_iv.begin());
    }
    return out;
}

// Flag 0x1 of 'saiz' and 'saio' adds the type of the information and a parameter (ISO/IEC 14496-12
// section 8.7.8). Without it the type is that of the track's scheme. Gives where the fields after
// them start, or 0 for information of another type.
[[nodiscard]] std::size_t aux_fields_at(std::span<const std::byte> body) {
    if ((u32(body, 0) & 0x1U) == 0) {
        return 4;
    }
    if (body.size() < 12) {
        return 0;
    }
    const std::uint32_t type = u32(body, 4);
    const bool ours = type == fourcc("cenc") || type == fourcc("cbc1") || type == fourcc("cens") ||
                      type == fourcc("cbcs");
    return ours ? 12 : 0;
}

// A cursor over the group runs of a scope, one sample at a time.
class GroupCursor {
   public:
    explicit GroupCursor(std::span<const ScopeBoxes::GroupRun> runs) : runs_(runs) {}

    // The group index of the next sample: 0 after the last run.
    [[nodiscard]] std::uint32_t next() {
        while (run_ < runs_.size() && taken_ == runs_[run_].samples) {
            ++run_;
            taken_ = 0;
        }
        if (run_ == runs_.size()) {
            return 0;
        }
        ++taken_;
        return runs_[run_].index;
    }

   private:
    std::span<const ScopeBoxes::GroupRun> runs_;
    std::size_t run_ = 0;
    std::uint32_t taken_ = 0;
};

// Steps through the entries of a 'senc' body, whose sizes follow from what they hold.
class SencCursor {
   public:
    explicit SencCursor(std::span<const std::byte> body)
        : body_(body), has_map_((u32(body, 0) & 0x2U) != 0) {}

    [[nodiscard]] std::uint32_t count() const { return u32(body_, 4); }

    // The place and the size of the next entry, for a sample whose own IV has `iv_bytes`; nothing
    // when the body is too short for it.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::uint32_t>> next(std::uint8_t iv_bytes) {
        const std::size_t start = at_;
        std::size_t size = iv_bytes;
        if (has_map_) {
            if (body_.size() - at_ < size + 2) {
                return std::nullopt;
            }
            const std::size_t subsamples = (static_cast<std::size_t>(u8(body_, at_ + size)) << 8U) |
                                           u8(body_, at_ + size + 1);
            size += 2 + subsamples * kSubsampleBytes;
        }
        if (body_.size() - at_ < size) {
            return std::nullopt;
        }
        at_ += size;
        return std::pair{start, static_cast<std::uint32_t>(size)};
    }

   private:
    std::span<const std::byte> body_;
    std::size_t at_ = 8;
    bool has_map_;
};

}  // namespace

SampleParams read_tenc(std::span<const std::byte> body) {
    if (body.size() < 4) {
        return read_params({}, false);
    }
    // Version 0 has a reserved byte where version 1 has the pattern.
    SampleParams out = read_params(body.subspan(4), u8(body, 0) >= 1);
    out.readable = out.readable && u8(body, 0) <= 1;
    return out;
}

SampleParams read_seig(std::span<const std::byte> body) {
    SampleParams out = read_params(body, true);
    // The first bit says that the entry lists several keys, which later editions added.
    if (!body.empty() && (u8(body, 0) & 0x80U) != 0) {
        out.is_protected = true;
        out.readable = false;
    }
    return out;
}

// --- the boxes of a scope --------------------------------------------------------------------

bool ScopeBoxes::wants(std::uint32_t type) {
    return type == kSenc || type == kSaiz || type == kSaio || type == kSgpd || type == kSbgp ||
           type == kCsgp || type == kUuid;
}

void ScopeBoxes::fail(Status why) {
    if (status == Status::kOk) {
        status = why;
    }
}

void ScopeBoxes::take(std::uint32_t type, std::span<const std::byte> body) {
    if (type == kUuid) {
        const bool piff =
            body.size() >= kPiffSenc.size() &&
            std::ranges::equal(body.first(kPiffSenc.size()), kPiffSenc, {},
                               [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
        // A file may have both, the 'uuid' for older players: the 'senc' is the one to read.
        if (piff && !has_senc) {
            take_senc(body.subspan(kPiffSenc.size()));
            senc_is_piff = has_senc;
        }
    } else if (type == kSenc) {
        if (!has_senc || senc_is_piff) {
            take_senc(body);
            senc_is_piff = false;
        }
    } else if (type == kSaiz) {
        take_saiz(body);
    } else if (type == kSaio) {
        take_saio(body);
    } else if (type == kSgpd) {
        take_sgpd(body);
    } else if (type == kSbgp) {
        take_sbgp(body);
    } else if (type == kCsgp && body.size() >= 8 && u32(body, 4) == kSeig) {
        // The compact form of 'sbgp'. No program at hand writes one to check a reader with.
        fail(Status::kUnsupported);
    }
}

// Version and flags, a sample count, then an entry a sample: its IV, and with flag 0x2 a 16-bit
// count of subsamples and the map.
void ScopeBoxes::take_senc(std::span<const std::byte> body) {
    if (body.size() < 8) {
        fail(Status::kMalformed);
        return;
    }
    // Later versions put several keys in a sample, and flag 0x1 of PIFF's box replaces the
    // parameters of 'tenc'.
    if (u8(body, 0) != 0 || (u32(body, 0) & 0x1U) != 0) {
        fail(Status::kUnsupported);
        return;
    }
    senc.assign(body.begin(), body.end());
    has_senc = true;
}

void ScopeBoxes::take_saiz(std::span<const std::byte> body) {
    const std::size_t at = body.size() < 4 ? 0 : aux_fields_at(body);
    if (at == 0 || has_saiz) {
        return;
    }
    if (body.size() < at + 5) {
        fail(Status::kMalformed);
        return;
    }
    saiz_default = u8(body, at);
    saiz_count = u32(body, at + 1);
    if (saiz_default == 0) {
        const auto sizes = body.subspan(at + 5);
        if (sizes.size() < saiz_count) {
            fail(Status::kMalformed);
            return;
        }
        saiz_sizes.reserve(saiz_count);
        for (const std::byte size : sizes.first(saiz_count)) {
            saiz_sizes.push_back(std::to_integer<std::uint8_t>(size));
        }
    }
    has_saiz = true;
}

void ScopeBoxes::take_saio(std::span<const std::byte> body) {
    const std::size_t at = body.size() < 4 ? 0 : aux_fields_at(body);
    if (at == 0 || has_saio) {
        return;
    }
    const std::size_t width = u8(body, 0) == 0 ? 4 : 8;
    if (body.size() < at + 4 || (body.size() - at - 4) / width < u32(body, at)) {
        fail(Status::kMalformed);
        return;
    }
    const std::uint32_t count = u32(body, at);
    saio_offsets.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t entry = at + 4 + i * width;
        saio_offsets.push_back(width == 4 ? u32(body, entry) : u64(body, entry));
    }
    has_saio = true;
}

// ISO/IEC 14496-12 section 8.9.3: the grouping type, for version 1 the length of every entry (0
// when each one states its own), for version 2 and up the group of samples in no group, then the
// entries. Version 0 states no length, so an entry of it cannot be told from the next.
void ScopeBoxes::take_sgpd(std::span<const std::byte> body) {
    if (body.size() < 8 || u32(body, 4) != kSeig || !groups.empty()) {
        return;
    }
    const std::uint8_t version = u8(body, 0);
    if (version == 0) {
        fail(Status::kUnsupported);
        return;
    }
    std::size_t at = 8;
    const auto need = [&](std::size_t bytes) { return body.size() - at >= bytes; };
    if (!need(version >= 2 ? 12 : 8)) {
        fail(Status::kMalformed);
        return;
    }
    const std::uint32_t length = u32(body, at);
    at += 4;
    if (version >= 2) {
        default_group = u32(body, at);
        at += 4;
    }
    const std::uint32_t count = u32(body, at);
    at += 4;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::size_t size = length;
        if (length == 0) {
            if (!need(4)) {
                fail(Status::kMalformed);
                return;
            }
            size = u32(body, at);
            at += 4;
        }
        if (size == 0 || !need(size)) {
            fail(Status::kMalformed);
            return;
        }
        groups.push_back(read_seig(body.subspan(at, size)));
        at += size;
    }
}

// Section 8.9.2: the grouping type, for version 1 a parameter, then runs of samples.
void ScopeBoxes::take_sbgp(std::span<const std::byte> body) {
    if (body.size() < 8 || u32(body, 4) != kSeig || !runs.empty()) {
        return;
    }
    const std::size_t at = u8(body, 0) >= 1 ? 12 : 8;
    if (body.size() < at + 4 || (body.size() - at - 4) / 8 < u32(body, at)) {
        fail(Status::kMalformed);
        return;
    }
    const std::uint32_t count = u32(body, at);
    runs.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t entry = at + 4 + static_cast<std::size_t>(i) * 8;
        runs.push_back(GroupRun{.samples = u32(body, entry), .index = u32(body, entry + 4)});
    }
}

// --- the track -------------------------------------------------------------------------------

TrackDecryptor::TrackDecryptor(std::shared_ptr<const base::crypto::DecryptionKeys> keys,
                               std::vector<EntryEncryption> entries)
    : keys_(std::move(keys)), entries_(std::move(entries)) {}

Status TrackDecryptor::add_track(ScopeBoxes boxes, const ScopeSamples& samples,
                                 std::span<std::uint32_t> records) {
    track_groups_ = std::move(boxes.groups);
    boxes.groups.clear();
    track_default_group_ = boxes.default_group;
    return resolve(boxes, samples, records);
}

Status TrackDecryptor::add_fragment(const ScopeBoxes& boxes, const ScopeSamples& samples,
                                    std::span<std::uint32_t> records) {
    return resolve(boxes, samples, records);
}

// The parameters that a group index stands for, or nothing for one that names no description.
const SampleParams* TrackDecryptor::group_of(const ScopeBoxes& boxes, std::uint32_t index) const {
    const auto pick = [](const std::vector<SampleParams>& groups,
                         std::uint32_t at) -> const SampleParams* {
        return at >= 1 && at <= groups.size() ? &groups[at - 1] : nullptr;
    };
    if (index > kFragmentGroupBase) {
        return pick(boxes.groups, index - kFragmentGroupBase);
    }
    const SampleParams* of_track = pick(track_groups_, index);
    // Some writers count a fragment's own descriptions from 1 as well. The movie's description is
    // the one meant when there is one.
    return of_track != nullptr ? of_track : pick(boxes.groups, index);
}

std::uint32_t TrackDecryptor::parameters_for(Scheme scheme, const SampleParams& params) {
    const auto [known, added] = known_parameters_.try_emplace(
        std::pair{scheme, params}, static_cast<std::uint32_t>(parameters_.size()));
    if (added) {
        parameters_.push_back(
            Parameters{.scheme = scheme,
                       .params = params,
                       .key = keys_->find(std::as_bytes(std::span{params.key_id}))});
    }
    return known->second;
}

Status TrackDecryptor::resolve(const ScopeBoxes& boxes, const ScopeSamples& samples,
                               std::span<std::uint32_t> records) {
    // What each sample's parameters are. nullptr is a clear sample.
    const auto entry_of = [&](std::size_t i) -> const EntryEncryption* {
        const std::uint32_t index = samples.entries[i];
        return index >= 1 && index <= entries_.size() ? &entries_[index - 1] : nullptr;
    };
    std::fill(records.begin(), records.end(), kClear);

    GroupCursor group_cursor{boxes.runs};
    std::vector<const SampleParams*> params(records.size(), nullptr);
    bool any_protected = false;
    for (std::size_t i = 0; i < records.size(); ++i) {
        const std::uint32_t group = group_cursor.next();
        const EntryEncryption* entry = entry_of(i);
        if (entry == nullptr) {
            return Status::kMalformed;
        }
        if (!entry->is_protected) {
            continue;  // a clear sample entry has no protection for a group to change
        }
        const SampleParams* used = &entry->defaults;
        const std::uint32_t index =
            group != 0 ? group
                       : (boxes.default_group != 0 ? boxes.default_group : track_default_group_);
        if (index != 0) {
            used = group_of(boxes, index);
            if (used == nullptr) {
                return Status::kMalformed;
            }
        }
        if (used->is_protected && (!used->readable || entry->scheme == Scheme::kUnknown)) {
            return Status::kUnsupported;
        }
        params[i] = used;
        any_protected = any_protected || used->is_protected;
    }
    if (!any_protected) {
        return Status::kOk;
    }
    if (boxes.status != Status::kOk) {
        return boxes.status;
    }

    // Where each sample's auxiliary information is in store_.
    std::vector<std::pair<std::size_t, std::uint32_t>> aux(records.size(), {0, 0});
    if (boxes.has_senc) {
        SencCursor cursor{boxes.senc};
        const std::size_t base = store_.size();
        const std::size_t listed = cursor.count();
        // An entry for every sample, or for the protected ones only.
        const auto protected_samples = static_cast<std::size_t>(std::ranges::count_if(
            params, [](const SampleParams* p) { return p != nullptr && p->is_protected; }));
        const bool only_protected = listed != records.size() && listed == protected_samples;
        if (listed != records.size() && !only_protected) {
            return Status::kMalformed;
        }
        for (std::size_t i = 0; i < records.size(); ++i) {
            const bool is_protected = params[i] != nullptr && params[i]->is_protected;
            if (only_protected && !is_protected) {
                continue;
            }
            const auto entry = cursor.next(is_protected ? params[i]->iv_bytes : std::uint8_t{0});
            if (!entry.has_value()) {
                return Status::kMalformed;
            }
            aux[i] = {base + entry->first, entry->second};
        }
        if (boxes.senc.size() > kMaxStoreBytes - store_.size()) {
            return Status::kLimit;
        }
        store_.insert(store_.end(), boxes.senc.begin(), boxes.senc.end());
    } else if (boxes.has_saiz && boxes.has_saio && boxes.saiz_count != 0) {
        if (boxes.saiz_count > records.size() ||
            (boxes.saio_offsets.size() != 1 &&
             boxes.saio_offsets.size() != samples.run_starts.size())) {
            return Status::kMalformed;
        }
        std::size_t run = 0;
        for (std::size_t i = 0; i < boxes.saiz_count; ++i) {
            const bool starts = i == 0 || (run < boxes.saio_offsets.size() &&
                                           boxes.saio_offsets.size() != 1 &&
                                           samples.run_starts[run] == i);
            if (starts) {
                // Two runs that start at one sample: the first of them has none.
                while (boxes.saio_offsets.size() != 1 && run + 1 < samples.run_starts.size() &&
                       samples.run_starts[run + 1] == i) {
                    ++run;
                }
                const std::uint64_t offset = boxes.saio_offsets[run];
                if (offset > UINT64_MAX / 2 || samples.base > UINT64_MAX / 2) {
                    return Status::kMalformed;
                }
                fetches_.push_back(
                    Fetch{.offset = samples.base + offset, .bytes = 0, .store_at = store_.size()});
                ++run;
            }
            const std::uint32_t size =
                boxes.saiz_default != 0 ? boxes.saiz_default : boxes.saiz_sizes[i];
            if (size > kMaxStoreBytes - store_.size()) {
                return Status::kLimit;
            }
            aux[i] = {store_.size(), size};
            store_.resize(store_.size() + size);
            fetches_.back().bytes += size;
        }
    }

    for (std::size_t i = 0; i < records.size(); ++i) {
        if (params[i] == nullptr || !params[i]->is_protected) {
            continue;
        }
        const std::uint32_t parameters =
            parameters_for(entries_[samples.entries[i] - 1].scheme, *params[i]);
        const auto [at, size] = aux[i];
        if (size < params[i]->iv_bytes) {
            return Status::kMalformed;  // a sample that needs an IV and has none
        }
        records_.push_back(Record{.store_at = at, .bytes = size, .parameters = parameters});
        records[i] = static_cast<std::uint32_t>(records_.size());
    }
    return Status::kOk;
}

const TrackDecryptor::Fetch* TrackDecryptor::next_fetch() const {
    return next_fetch_ < fetches_.size() ? &fetches_[next_fetch_] : nullptr;
}

void TrackDecryptor::fetched(std::span<const std::byte> bytes) {
    const Fetch& fetch = fetches_[next_fetch_++];
    std::copy_n(bytes.begin(), std::min(bytes.size(), fetch.bytes),
                store_.begin() + static_cast<std::ptrdiff_t>(fetch.store_at));
}

bool TrackDecryptor::ready(std::uint32_t record) const {
    if (record == kClear) {
        return true;
    }
    const Fetch* fetch = next_fetch();
    const Record& wanted = records_[record - 1];
    return fetch == nullptr || wanted.bytes == 0 ||
           wanted.store_at + wanted.bytes <= fetch->store_at;
}

Status TrackDecryptor::decrypt(std::uint32_t record, std::span<std::byte> sample) {
    const Record& entry = records_[record - 1];
    Parameters& used = parameters_[entry.parameters];
    last_key_id_ = used.params.key_id;
    first_of_its_key_ = !std::exchange(used.used, true);
    if (used.key == nullptr) {
        return Status::kMissingKey;
    }
    const auto aux = std::span<const std::byte>{store_}.subspan(entry.store_at, entry.bytes);
    base::crypto::AesBlock iv = used.params.constant_iv;
    if (used.params.iv_bytes != 0) {
        iv = {};
        std::copy_n(aux.begin(), used.params.iv_bytes, iv.begin());
    }
    // A subsample map is a 16-bit count and the entries. A count of 0 is no map.
    auto map = aux.subspan(used.params.iv_bytes);
    if (!map.empty()) {
        if (map.size() < 2) {
            return Status::kMalformed;
        }
        const std::size_t count = (static_cast<std::size_t>(u8(map, 0)) << 8U) | u8(map, 1);
        map = map.subspan(2);
        if (map.size() / kSubsampleBytes < count) {
            return Status::kMalformed;
        }
        map = map.first(count * kSubsampleBytes);
    }
    const bool decrypted = decrypt_sample(
        used.scheme, *used.key, iv,
        Pattern{.crypt = used.params.crypt_blocks, .skip = used.params.skip_blocks}, map, sample);
    return decrypted ? Status::kOk : Status::kMalformed;
}

}  // namespace iclforge::containers::detail::cenc
