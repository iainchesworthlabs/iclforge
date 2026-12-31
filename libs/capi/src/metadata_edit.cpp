#include <array>
#include <optional>
#include <span>

#include "iclforge/ac3/io/metadata_edit.hpp"

#include "internal.hpp"

// The C API over iclforge::ac3::io's metadata edits of a finished AC-3 or E-AC-3 stream.

namespace {

namespace io = iclforge::ac3::io;
using iclforge_c::guard;

[[nodiscard]] iclforge_status_t from_cpp(io::EditError error) {
    switch (error) {
        case io::EditError::kBadSyncWord:
            return ICLFORGE_ERROR_EDIT_BAD_SYNC_WORD;
        case io::EditError::kTruncated:
            return ICLFORGE_ERROR_EDIT_TRUNCATED;
        case io::EditError::kUnsupportedBsid:
            return ICLFORGE_ERROR_EDIT_UNSUPPORTED_BSID;
        case io::EditError::kReservedValue:
            return ICLFORGE_ERROR_EDIT_RESERVED_VALUE;
        case io::EditError::kFieldAbsent:
            return ICLFORGE_ERROR_EDIT_FIELD_ABSENT;
        case io::EditError::kOutOfRange:
            return ICLFORGE_ERROR_EDIT_OUT_OF_RANGE;
        case io::EditError::kCannotInsert:
            return ICLFORGE_ERROR_EDIT_CANNOT_INSERT;
        case io::EditError::kNoSpareBits:
            return ICLFORGE_ERROR_EDIT_NO_SPARE_BITS;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

// The C++ fields that hold a byte cannot say that a value is out of range, so it is said here.
[[nodiscard]] bool fits(const iclforge_metadata_edit_t& edit) {
    const auto is_byte = [](int has, int value) {
        return has == 0 || (value >= 0 && value <= 255);
    };
    return is_byte(edit.has_compr, edit.compr) && is_byte(edit.has_compr2, edit.compr2);
}

[[nodiscard]] io::MetadataEdit to_cpp(const iclforge_metadata_edit_t& edit) {
    io::MetadataEdit out;
    if (edit.has_dialnorm != 0) {
        out.dialnorm = edit.dialnorm;
    }
    if (edit.has_dialnorm2 != 0) {
        out.dialnorm2 = edit.dialnorm2;
    }
    if (edit.has_compr != 0) {
        out.compr = static_cast<std::uint8_t>(edit.compr);
    }
    if (edit.has_compr2 != 0) {
        out.compr2 = static_cast<std::uint8_t>(edit.compr2);
    }
    if (edit.has_bsmod != 0) {
        out.bsmod = edit.bsmod;
    }
    if (edit.has_dsurmod != 0) {
        out.dsurmod = edit.dsurmod;
    }
    return out;
}

template <typename T>
void put(const std::optional<T>& from, int& has, int& value) {
    has = from.has_value() ? 1 : 0;
    value = from.has_value() ? static_cast<int>(*from) : 0;
}

template <typename T>
[[nodiscard]] int code_or_absent(const std::optional<T>& from) {
    return from.has_value() ? static_cast<int>(*from) : -1;
}

}  // namespace

extern "C" {

iclforge_status_t iclforge_metadata_edit_stream(uint8_t* stream, size_t size,
                                                const iclforge_metadata_edit_t* edit,
                                                iclforge_metadata_edit_summary_t* summary) {
    if (stream == nullptr || edit == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    if (!fits(*edit)) {
        return ICLFORGE_ERROR_EDIT_OUT_OF_RANGE;
    }
    return guard([&]() -> iclforge_status_t {
        const auto edited = io::edit_stream_metadata(
            std::as_writable_bytes(std::span<uint8_t>{stream, size}), to_cpp(*edit));
        if (!edited) {
            return from_cpp(edited.error());
        }
        if (summary != nullptr) {
            *summary = {.syncframes = edited->syncframes,
                        .changed = edited->changed,
                        .grown = 0,
                        .added_bytes = 0};
        }
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_metadata_insert_stream(const uint8_t* stream, size_t size,
                                                  const iclforge_metadata_edit_t* edit,
                                                  int next_ac3_bit_rate,
                                                  iclforge_bytes_t** out_stream,
                                                  iclforge_metadata_edit_summary_t* summary) {
    if (stream == nullptr || edit == nullptr || out_stream == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    if (!fits(*edit)) {
        return ICLFORGE_ERROR_EDIT_OUT_OF_RANGE;
    }
    return guard([&]() -> iclforge_status_t {
        auto inserted = io::insert_stream_metadata(
            std::as_bytes(std::span<const uint8_t>{stream, size}), to_cpp(*edit),
            next_ac3_bit_rate != 0 ? io::Ac3InsertSize::kNextBitRate : io::Ac3InsertSize::kKeep);
        if (!inserted) {
            return from_cpp(inserted.error());
        }
        const iclforge_metadata_edit_summary_t counts{.syncframes = inserted->summary.syncframes,
                                                      .changed = inserted->summary.changed,
                                                      .grown = inserted->grown,
                                                      .added_bytes = inserted->added_bytes};
        *out_stream =
            std::make_unique<iclforge_bytes>(iclforge_bytes{.data = std::move(inserted->bytes)})
                .release();
        if (summary != nullptr) {
            *summary = counts;
        }
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_read_frame_metadata(const uint8_t* frame, size_t size,
                                               iclforge_frame_metadata_t* metadata) {
    if (frame == nullptr || metadata == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto read =
            io::read_frame_metadata(std::as_bytes(std::span<const uint8_t>{frame, size}));
        if (!read) {
            return from_cpp(read.error());
        }
        constexpr std::array kBlocks{1, 2, 3, 6};  // A/52 Table E2.15, numblkscod
        iclforge_frame_metadata_t out{};
        out.is_eac3 = read->kind == io::StreamKind::kAc3 ? 0 : 1;
        out.bsid = read->bsid;
        out.bytes = read->bytes;
        out.sample_rate = iclforge_c::from_cpp(read->sample_rate);
        out.stream_type = read->strmtyp;
        out.substream_id = read->substreamid;
        out.blocks = kBlocks[static_cast<std::size_t>(read->numblkscod) % kBlocks.size()];
        out.acmod = iclforge_c::from_cpp(read->acmod);
        out.lfe = read->lfe ? 1 : 0;
        out.fields.has_dialnorm = 1;
        out.fields.dialnorm = read->dialnorm;
        put(read->dialnorm2, out.fields.has_dialnorm2, out.fields.dialnorm2);
        put(read->compr, out.fields.has_compr, out.fields.compr);
        put(read->compr2, out.fields.has_compr2, out.fields.compr2);
        put(read->bsmod, out.fields.has_bsmod, out.fields.bsmod);
        put(read->dsurmod, out.fields.has_dsurmod, out.fields.dsurmod);
        if (read->cmixlev) {
            out.has_centre_mix_level = 1;
            out.centre_mix_level = iclforge_c::from_cpp(*read->cmixlev);
        }
        if (read->surmixlev) {
            out.has_surround_mix_level = 1;
            out.surround_mix_level = iclforge_c::from_cpp(*read->surmixlev);
        }
        const auto mix = read->mix.value_or(io::WireMixMetadata{});
        out.dmixmod = code_or_absent(mix.dmixmod);
        out.ltrtcmixlev = code_or_absent(mix.ltrtcmixlev);
        out.lorocmixlev = code_or_absent(mix.lorocmixlev);
        out.ltrtsurmixlev = code_or_absent(mix.ltrtsurmixlev);
        out.lorosurmixlev = code_or_absent(mix.lorosurmixlev);
        out.lfemixlevcod = code_or_absent(mix.lfemixlevcod);
        *metadata = out;
        return ICLFORGE_OK;
    });
}

}  // extern "C"
