#include "iclforge/truehd/core/syntax.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

#include "core/bit_io.hpp"
#include "core/huffman.hpp"
#include "iclforge/base/bitreader.hpp"
#include "iclforge/base/bitwriter.hpp"
#include "iclforge/truehd/core/crc.hpp"
#include "iclforge/truehd/core/error.hpp"
#include "iclforge/truehd/core/format.hpp"

namespace iclforge::inline v1::truehd {

namespace {

using detail::put_field;
using detail::put_signed;
using detail::read_signed;

constexpr Error truncated(std::string_view what) {
    return Error{ErrorKind::kTruncated, what};
}

// --- TH spec §9.2, filter_params() ---

[[nodiscard]] std::expected<FilterSpec, Error> read_filter(BitReader& reader, int max_order) {
    FilterSpec filter;
    filter.order = static_cast<std::uint8_t>(reader.read(4));
    if (filter.order > max_order) {
        return std::unexpected(
            Error{ErrorKind::kBadParameter, "filter order above the limit (TH spec §9.3)"});
    }
    if (filter.order == 0) {
        return filter;
    }
    filter.shift = static_cast<std::uint8_t>(reader.read(4));
    filter.coeff_bits = static_cast<std::uint8_t>(reader.read(5));
    filter.coeff_shift = static_cast<std::uint8_t>(reader.read(3));
    if (filter.coeff_bits < 1 || filter.coeff_bits > 16) {
        return std::unexpected(
            Error{ErrorKind::kBadParameter, "filter coefficient width outside 1..16"});
    }
    for (int i = 0; i < filter.order; ++i) {
        filter.coeff[static_cast<std::size_t>(i)] =
            read_signed(reader, filter.coeff_bits) * (1 << filter.coeff_shift);
    }
    // The state flag is sent for both filters (TH spec §9.2 says the IIR's alone; ERRATA.md).
    filter.has_state = reader.read(1) != 0;
    if (filter.has_state) {
        filter.state_bits = static_cast<std::uint8_t>(reader.read(4));
        filter.state_shift = static_cast<std::uint8_t>(reader.read(4));
        for (int i = 0; i < filter.order; ++i) {
            filter.state[static_cast<std::size_t>(i)] =
                filter.state_bits == 0
                    ? 0
                    : read_signed(reader, filter.state_bits) * (1 << filter.state_shift);
        }
    }
    return filter;
}

void write_filter(BitWriter& writer, const FilterSpec& filter) {
    put_field(writer, filter.order, 4);
    if (filter.order == 0) {
        return;
    }
    put_field(writer, filter.shift, 4);
    put_field(writer, filter.coeff_bits, 5);
    put_field(writer, filter.coeff_shift, 3);
    // The order field is four bits, so a spec can ask for more taps than the arrays hold (a
    // test writes order 9 to see the reader refuse it); the taps past the end are written as zero.
    const auto tap = [](const std::array<std::int32_t, kMaxFirOrder>& values, int i) {
        return static_cast<std::size_t>(i) < values.size() ? values[static_cast<std::size_t>(i)] : 0;
    };
    for (int i = 0; i < filter.order; ++i) {
        // The value is stored shifted left; the stream carries it shifted back.
        put_signed(writer, tap(filter.coeff, i) >> filter.coeff_shift, filter.coeff_bits);
    }
    put_field(writer, filter.has_state ? 1U : 0U, 1);
    if (filter.has_state) {
        put_field(writer, filter.state_bits, 4);
        put_field(writer, filter.state_shift, 4);
        for (int i = 0; i < filter.order && filter.state_bits > 0; ++i) {
            put_signed(writer, tap(filter.state, i) >> filter.state_shift, filter.state_bits);
        }
    }
}

// --- TH spec §10.2, matrix_parameters() ---

// The coefficients a matrix sends: one for each matrix channel and, in a stream without noise_type,
// the two noise channels after them (ERRATA.md entry 8). With noise_type set the matrix sends the
// matrix channels' coefficients alone and a 4 bit noise shift after them, which is what TH spec
// §10.2 lists (ERRATA.md entry 32; provisional, owner to confirm).
[[nodiscard]] int matrix_coefficients(const BlockContext& context) noexcept {
    return context.max_matrix_chan + 1 + (context.noise_type ? 0 : kNoiseChannels);
}

// TH spec §10.2.1a, restart sync 0x31EC: the matrix section of the object substream. Two present
// bits (A: this block changes the matrices; B: it sends their headers, and a section without
// them reuses the last ones and sends only coefficients), the count less one, the header of every
// matrix (output channel 4 bits, frac_bits 4, f_shift + 1 in 3, two reserved bits, four bits per
// matrix, and a presence mask over the matrix channels), the coefficients of every matrix, then
// the second precision term (A2, B2, C2; ERRATA.md entry 69). Provisional for what the owner's
// streams do not show.
[[nodiscard]] std::expected<void, Error> read_object_matrices(BitReader& reader,
                                                              const BlockContext& context,
                                                              MatrixSet& set) {
    // `set` is a new MatrixSet (read_block_header_into emplaces it); building one here and handing it
    // back by value put a 2.7 KB temporary on the decoder's stack.
    const int channels = context.max_matrix_chan + 1;
    const bool changed = reader.read(1) != 0;
    set.coeffs_sent = changed;
    if (changed) {
        const bool headers = reader.read(1) != 0;
        if (headers) {
            const unsigned count = reader.read(4) + 1;
            if (count > static_cast<unsigned>(kMaxObjectMatrices)) {
                return std::unexpected(
                    Error{ErrorKind::kBadParameter, "more than 16 primitive matrices"});
            }
            set.count = static_cast<std::uint8_t>(count);
            for (unsigned m = 0; m < count; ++m) {
                MatrixSpec& matrix = set.items[m];
                matrix.out_ch = static_cast<std::uint8_t>(reader.read(4));
                matrix.frac_bits = static_cast<std::uint8_t>(reader.read(4));
                matrix.f_shift = static_cast<std::int8_t>(static_cast<int>(reader.read(3)) - 1);
                matrix.field_2b = static_cast<std::uint8_t>(reader.read(2));
                matrix.field_m4 = static_cast<std::uint8_t>(reader.read(4));
                // Provisional (ERRATA.md entry 69): a matrix whose two bits are not 0 has the LSB
                // bypass, one bit a sample in the block data (1 and 2 seen).
                matrix.lsb_bypass = matrix.field_2b != 0;
                const std::uint32_t mask = reader.read(channels);
                for (int c = 0; c < channels; ++c) {
                    matrix.present[static_cast<std::size_t>(c)] = ((mask >> c) & 1U) != 0;
                }
                // New headers keep the extension widths of the matrix at the same place in the
                // last set (ERRATA.md entry 69).
                if (context.object_previous != nullptr && m < context.object_previous->count) {
                    matrix.ext_width = context.object_previous->items[m].ext_width;
                    matrix.ext_field2 = context.object_previous->items[m].ext_field2;
                }
            }
        } else {
            if (context.object_previous == nullptr || context.object_previous->count == 0) {
                return std::unexpected(Error{ErrorKind::kBadParameter,
                                             "object matrices reuse headers none were sent for"});
            }
            set = *context.object_previous;
            for (MatrixSpec& matrix : set.items) {
                matrix.coeff = {};
                matrix.ext_value = {};
            }
            set.extension = false;
            set.coeffs_sent = true;
            set.deltas_sent = false;
        }
        for (unsigned m = 0; m < set.count; ++m) {
            MatrixSpec& matrix = set.items[m];
            if (matrix.frac_bits - matrix.f_shift > 15) {
                return std::unexpected(
                    Error{ErrorKind::kBadParameter, "matrix coefficients finer than 2^-15"});
            }
            for (int c = 0; c < channels; ++c) {
                const auto index = static_cast<std::size_t>(c);
                if (matrix.present[index]) {
                    matrix.coeff[index] = read_signed(reader, matrix.frac_bits + 2);
                }
            }
        }
    } else if (context.object_previous != nullptr) {
        set = *context.object_previous;  // the matrices and their running state stand
        set.extension = false;
        set.coeffs_sent = false;
        set.deltas_sent = false;
    }
    // The extension (A2, B2, C2; ERRATA.md entry 69): slopes of the coefficients, for a moving
    // object. A2 says the extension is on; B2 that this section replaces the deltas (else the deltas
    // stand); C2 that the width of the deltas of every matrix follows (4 bits, then 2 bits that
    // scale the delta), else the last widths stand. A matrix with width w sends a delta of w + 1 bits for each coefficient it has;
    // a matrix of width 0 sends none.
    if (reader.read(1) != 0) {
        set.extension = true;
        if (reader.read(1) != 0) {
            set.deltas_sent = true;
            if (reader.read(1) != 0) {
                for (unsigned m = 0; m < set.count; ++m) {
                    MatrixSpec& matrix = set.items[m];
                    matrix.ext_width = static_cast<std::uint8_t>(reader.read(4));
                    matrix.ext_field2 = static_cast<std::uint8_t>(reader.read(2));
                }
            }
            for (unsigned m = 0; m < set.count; ++m) {
                MatrixSpec& matrix = set.items[m];
                if (matrix.ext_width == 0) {
                    continue;
                }
                for (int c = 0; c < channels; ++c) {
                    const auto index = static_cast<std::size_t>(c);
                    if (matrix.present[index]) {
                        matrix.ext_value[index] = read_signed(reader, matrix.ext_width + 1);
                    }
                }
            }
        }
    }
    return {};
}

void write_object_matrices(BitWriter& writer, const BlockContext& context, const MatrixSet& set) {
    const ObjectSectionForm& form = set.form;
    if (set.count == 0 && form.change) {
        put_field(writer, 0, 1);  // A: no change
        put_field(writer, 0, 1);  // no second precision term
        return;
    }
    const int channels = context.max_matrix_chan + 1;
    const auto count = std::min<std::size_t>(set.count, set.items.size());
    put_field(writer, form.change ? 1U : 0U, 1);  // A
    if (form.change) {
        put_field(writer, form.headers ? 1U : 0U, 1);  // B
        if (form.headers) {
            put_field(writer, set.count - 1U, 4);
            for (std::size_t m = 0; m < count; ++m) {
                const MatrixSpec& matrix = set.items[m];
                std::uint32_t mask = 0;
                for (int c = 0; c < channels; ++c) {
                    if (matrix.present[static_cast<std::size_t>(c)]) {
                        mask |= 1U << c;
                    }
                }
                put_field(writer, matrix.out_ch, 4);
                put_field(writer, matrix.frac_bits, 4);
                put_field(writer, static_cast<unsigned>(matrix.f_shift + 1), 3);
                // field_2b is the number of bypass bits a sample (ERRATA.md entry 69); a bypass
                // without a count sends one.
                put_field(
                    writer,
                    matrix.lsb_bypass ? std::max<unsigned>(matrix.field_2b, 1U) : matrix.field_2b,
                    2);
                put_field(writer, matrix.field_m4, 4);
                put_field(writer, mask, channels);
            }
        }
        for (std::size_t m = 0; m < count; ++m) {
            const MatrixSpec& matrix = set.items[m];
            for (int c = 0; c < channels; ++c) {
                const auto index = static_cast<std::size_t>(c);
                if (matrix.present[index]) {
                    put_signed(writer, matrix.coeff[index], matrix.frac_bits + 2);
                }
            }
        }
    }
    put_field(writer, form.extension ? 1U : 0U, 1);  // A2
    if (!form.extension) {
        return;
    }
    put_field(writer, form.deltas ? 1U : 0U, 1);  // B2
    if (!form.deltas) {
        return;
    }
    put_field(writer, form.widths ? 1U : 0U, 1);  // C2
    if (form.widths) {
        for (std::size_t m = 0; m < count; ++m) {
            put_field(writer, set.items[m].ext_width, 4);
            put_field(writer, set.items[m].ext_field2, 2);
        }
    }
    for (std::size_t m = 0; m < count; ++m) {
        const MatrixSpec& matrix = set.items[m];
        if (matrix.ext_width == 0) {
            continue;
        }
        for (int c = 0; c < channels; ++c) {
            const auto index = static_cast<std::size_t>(c);
            if (matrix.present[index]) {
                put_signed(writer, matrix.ext_value[index], matrix.ext_width + 1);
            }
        }
    }
}

// Reads the matrix section into `set`. The standard section fills the matrices 0 to count - 1 and
// leaves the ones after them as they were (a decoder that reads a header a block does not need to
// clear the rest); the object section replaces the whole set.
[[nodiscard]] std::expected<void, Error> read_matrices(BitReader& reader,
                                                       const BlockContext& context,
                                                       MatrixSet& set) {
    if (context.object_matrices) {
        return read_object_matrices(reader, context, set);
    }
    const unsigned count = reader.read(4);
    if (count > kMaxMatrices) {
        return std::unexpected(Error{ErrorKind::kBadParameter, "more than 15 primitive matrices"});
    }
    set.count = static_cast<std::uint8_t>(count);
    set.extension = false;
    set.coeffs_sent = false;
    set.deltas_sent = false;
    set.form = ObjectSectionForm{};
    // The streams carry a coefficient for each of the matrix channels and the two noise channels,
    // where TH spec §10.2 lists max_chan + 1 (ERRATA.md).
    const int coefficients = matrix_coefficients(context);
    for (unsigned m = 0; m < count; ++m) {
        MatrixSpec& matrix = set.items[m];
        matrix = MatrixSpec{};
        matrix.out_ch = static_cast<std::uint8_t>(reader.read(4));
        matrix.frac_bits = static_cast<std::uint8_t>(reader.read(4));
        matrix.lsb_bypass = reader.read(1) != 0;
        // The field is 4 bits and a row buffer has 16 rows. The owner's discs send output channel 15
        // in a 12 channel substream (max_matrix_chan 11), so the field is not held to
        // max_matrix_chan (ERRATA.md entry 65).
        // frac_bits is 4 bits wide: every value is a width (frac_bits + 2); 15 is seen in substream 3
        // of the owner's discs, where the encoder sends finer coefficients (ERRATA.md entry 60).
        for (int c = 0; c < coefficients; ++c) {
            const auto index = static_cast<std::size_t>(c);
            matrix.present[index] = reader.read(1) != 0;
            if (matrix.present[index]) {
                matrix.coeff[index] = read_signed(reader, matrix.frac_bits + 2);
            }
        }
        if (context.noise_type) {
            matrix.noise_shift = static_cast<std::uint8_t>(reader.read(4));
        }
    }
    return {};
}

void write_matrices(BitWriter& writer, const BlockContext& context, const MatrixSet& set) {
    if (context.object_matrices) {
        write_object_matrices(writer, context, set);
        return;
    }
    put_field(writer, set.count, 4);
    const int coefficients = matrix_coefficients(context);
    for (unsigned m = 0; m < set.count && m < set.items.size(); ++m) {
        const MatrixSpec& matrix = set.items[m];
        put_field(writer, matrix.out_ch, 4);
        put_field(writer, matrix.frac_bits, 4);
        put_field(writer, matrix.lsb_bypass ? 1U : 0U, 1);
        for (int c = 0; c < coefficients; ++c) {
            const auto index = static_cast<std::size_t>(c);
            put_field(writer, matrix.present[index] ? 1U : 0U, 1);
            if (matrix.present[index]) {
                put_signed(writer, matrix.coeff[index], matrix.frac_bits + 2);
            }
        }
        if (context.noise_type) {
            put_field(writer, matrix.noise_shift, 4);
        }
    }
}

}  // namespace

HuffmanCode huffman_code(int huff_type, int symbol) noexcept {
    const auto find = [symbol](const auto& book) noexcept {
        for (const detail::BookEntry& entry : book) {
            if (entry.symbol == symbol) {
                return HuffmanCode{entry.code, entry.bits};
            }
        }
        return HuffmanCode{};
    };
    switch (huff_type) {
        case 1:
            return find(detail::kBook1);
        case 2:
            return find(detail::kBook2);
        case 3:
            return find(detail::kBook3);
        default:
            return HuffmanCode{};
    }
}

std::expected<RestartHeader, Error> read_restart_header(BitReader& reader,
                                                        std::span<const std::byte> data,
                                                        bool verify_crc) {
    const std::size_t start = reader.bit_position();
    RestartHeader header;
    header.sync = static_cast<std::uint16_t>(reader.read(14));
    if (header.sync != kRestartSyncStandard && header.sync != kRestartSyncNoise &&
        header.sync != kRestartSyncAtmos) {
        return std::unexpected(
            Error{ErrorKind::kBadRestartSync, "restart sync is not 0x31EA, 0x31EB or 0x31EC"});
    }
    header.output_timing = static_cast<std::uint16_t>(reader.read(16));
    header.min_chan = static_cast<std::uint8_t>(reader.read(4));
    header.max_chan = static_cast<std::uint8_t>(reader.read(4));
    header.max_matrix_chan = static_cast<std::uint8_t>(reader.read(4));
    header.noise_shift = static_cast<std::uint8_t>(reader.read(4));
    header.noisegen_seed = reader.read(23);
    header.max_shift = static_cast<std::uint8_t>(reader.read(4));
    header.max_lsbs = static_cast<std::uint8_t>(reader.read(5));
    header.max_bits = static_cast<std::uint8_t>(reader.read(5));
    header.max_bits_repeat = static_cast<std::uint8_t>(reader.read(5));
    header.data_check_present = reader.read(1) != 0;
    header.lossless_check = static_cast<std::uint8_t>(reader.read(8));
    header.tail = static_cast<std::uint16_t>(reader.read(16));
    for (int ch = 0; ch <= header.max_matrix_chan; ++ch) {
        header.ch_assign[static_cast<std::size_t>(ch)] = static_cast<std::uint8_t>(reader.read(6));
    }
    const std::size_t crc_bit = reader.bit_position();
    header.crc = static_cast<std::uint8_t>(reader.read(8));
    if (reader.overflowed()) {
        return std::unexpected(truncated("restart header"));
    }
    if (verify_crc && restart_header_crc(data, start, crc_bit) != header.crc) {
        return std::unexpected(Error{ErrorKind::kBadRestartCrc, "restart header CRC"});
    }
    // min_chan one above max_chan is a substream with no channel of its own, whose matrices alone
    // make its presentation. A mono stream's second substream is one (2, 1 and max_matrix_chan 0:
    // one output of the two channels before it), so max_chan may be above max_matrix_chan there
    // (ERRATA.md entry 102).
    const bool codes_no_channel = header.min_chan == header.max_chan + 1;
    if (!codes_no_channel &&
        (header.min_chan > header.max_chan || header.max_chan > header.max_matrix_chan)) {
        return std::unexpected(
            Error{ErrorKind::kBadParameter, "restart header channel range (TH spec §7.4)"});
    }
    for (int ch = 0; ch <= header.max_matrix_chan; ++ch) {
        if (header.ch_assign[static_cast<std::size_t>(ch)] > header.max_matrix_chan) {
            return std::unexpected(
                Error{ErrorKind::kBadParameter, "ch_assign above max_matrix_chan (TH spec §7.4)"});
        }
    }
    return header;
}

void write_restart_header(BitWriter& writer, const RestartHeader& header) {
    BitWriter bits;
    put_field(bits, header.sync, 14);
    put_field(bits, header.output_timing, 16);
    put_field(bits, header.min_chan, 4);
    put_field(bits, header.max_chan, 4);
    put_field(bits, header.max_matrix_chan, 4);
    put_field(bits, header.noise_shift, 4);
    put_field(bits, header.noisegen_seed & 0x7FFFFFU, 23);
    put_field(bits, header.max_shift, 4);
    put_field(bits, header.max_lsbs, 5);
    put_field(bits, header.max_bits, 5);
    put_field(bits, header.max_bits_repeat, 5);
    put_field(bits, header.data_check_present ? 1U : 0U, 1);
    put_field(bits, header.lossless_check, 8);
    put_field(bits, header.tail, 16);
    for (int ch = 0; ch <= header.max_matrix_chan; ++ch) {
        put_field(bits, header.ch_assign[static_cast<std::size_t>(ch)] & 0x3FU, 6);
    }
    const std::size_t crc_bit = bits.bit_count();
    const std::uint8_t crc = restart_header_crc(bits.bytes(), 0, crc_bit);
    put_field(bits, crc, 8);
    writer.append(bits);
}

std::expected<void, Error> read_block_header_into(BitReader& reader, const BlockContext& context,
                                                  BlockHeaderSpec& header) {
    header.presence_flags.reset();
    header.block_size.reset();
    header.matrices.reset();
    header.output_shift.reset();
    header.quant_step.reset();
    std::uint8_t flags = context.presence_flags;
    // new_guards exists only while bit 0 is set (TH spec §8.2); a block that clears it cannot
    // replace the flags again until the next restart.
    if ((flags & presence::kGuards) != 0 && reader.read(1) != 0) {
        flags = static_cast<std::uint8_t>(reader.read(8));
        header.presence_flags = flags;
    }
    if ((flags & presence::kBlockSize) != 0 && reader.read(1) != 0) {
        header.block_size = static_cast<std::uint16_t>(reader.read(9));
    }
    if ((flags & presence::kMatrix) != 0 && reader.read(1) != 0) {
        MatrixSet& set = header.matrices.emplace();
        if (auto matrices = read_matrices(reader, context, set); !matrices) {
            return std::unexpected(matrices.error());
        }
    }
    if ((flags & presence::kOutputShift) != 0 && reader.read(1) != 0) {
        std::array<std::int8_t, kMaxChannels> shifts{};
        for (int ch = 0; ch <= context.max_matrix_chan; ++ch) {
            shifts[static_cast<std::size_t>(ch)] = static_cast<std::int8_t>(read_signed(reader, 4));
        }
        header.output_shift = shifts;
    }
    if ((flags & presence::kQuantStep) != 0 && reader.read(1) != 0) {
        std::array<std::uint8_t, kMaxChannels> steps{};
        for (int ch = 0; ch <= context.max_chan; ++ch) {
            steps[static_cast<std::size_t>(ch)] = static_cast<std::uint8_t>(reader.read(4));
        }
        header.quant_step = steps;
    }
    // The loop over the channels' parameters is not gated by the flags (TH spec §8.2).
    for (int ch = context.min_chan; ch <= context.max_chan; ++ch) {
        ChannelUpdate& update = header.channels[static_cast<std::size_t>(ch)];
        update.present = false;
        update.fir.reset();
        update.iir.reset();
        update.huff_offset.reset();
        update.huff_type = 0;
        update.huff_lsbs = 0;
        if (reader.read(1) == 0) {
            continue;
        }
        update.present = true;
        if ((flags & presence::kFir) != 0 && reader.read(1) != 0) {
            auto fir = read_filter(reader, kMaxFirOrder);
            if (!fir) {
                return std::unexpected(fir.error());
            }
            if (fir->has_state) {
                return std::unexpected(
                    Error{ErrorKind::kBadParameter, "a FIR filter with state (TH spec §9.2)"});
            }
            update.fir = *fir;
        }
        if ((flags & presence::kIir) != 0 && reader.read(1) != 0) {
            auto iir = read_filter(reader, kMaxIirOrder);
            if (!iir) {
                return std::unexpected(iir.error());
            }
            update.iir = *iir;
        }
        if ((flags & presence::kHuffOffset) != 0 && reader.read(1) != 0) {
            update.huff_offset = read_signed(reader, 15);
        }
        update.huff_type = static_cast<std::uint8_t>(reader.read(2));
        update.huff_lsbs = static_cast<std::uint8_t>(reader.read(5));
    }
    if (reader.overflowed()) {
        return std::unexpected(truncated("block header"));
    }
    return {};
}

std::expected<BlockHeaderSpec, Error> read_block_header(BitReader& reader,
                                                        const BlockContext& context) {
    BlockHeaderSpec header;
    if (auto read = read_block_header_into(reader, context, header); !read) {
        return std::unexpected(read.error());
    }
    return header;
}

void write_block_header(BitWriter& writer, const BlockContext& context,
                        const BlockHeaderSpec& header) {
    std::uint8_t flags = context.presence_flags;
    if ((flags & presence::kGuards) != 0) {
        put_field(writer, header.presence_flags ? 1U : 0U, 1);
        if (header.presence_flags) {
            flags = *header.presence_flags;
            put_field(writer, flags, 8);
        }
    }
    if ((flags & presence::kBlockSize) != 0) {
        put_field(writer, header.block_size ? 1U : 0U, 1);
        if (header.block_size) {
            put_field(writer, *header.block_size & 0x1FFU, 9);
        }
    }
    if ((flags & presence::kMatrix) != 0) {
        put_field(writer, header.matrices ? 1U : 0U, 1);
        if (header.matrices) {
            write_matrices(writer, context, *header.matrices);
        }
    }
    if ((flags & presence::kOutputShift) != 0) {
        put_field(writer, header.output_shift ? 1U : 0U, 1);
        if (header.output_shift) {
            for (int ch = 0; ch <= context.max_matrix_chan; ++ch) {
                put_signed(writer, (*header.output_shift)[static_cast<std::size_t>(ch)], 4);
            }
        }
    }
    if ((flags & presence::kQuantStep) != 0) {
        put_field(writer, header.quant_step ? 1U : 0U, 1);
        if (header.quant_step) {
            for (int ch = 0; ch <= context.max_chan; ++ch) {
                put_field(writer, (*header.quant_step)[static_cast<std::size_t>(ch)] & 0xFU, 4);
            }
        }
    }
    for (int ch = context.min_chan; ch <= context.max_chan; ++ch) {
        const ChannelUpdate& update = header.channels[static_cast<std::size_t>(ch)];
        put_field(writer, update.present ? 1U : 0U, 1);
        if (!update.present) {
            continue;
        }
        if ((flags & presence::kFir) != 0) {
            put_field(writer, update.fir ? 1U : 0U, 1);
            if (update.fir) {
                write_filter(writer, *update.fir);
            }
        }
        if ((flags & presence::kIir) != 0) {
            put_field(writer, update.iir ? 1U : 0U, 1);
            if (update.iir) {
                write_filter(writer, *update.iir);
            }
        }
        if ((flags & presence::kHuffOffset) != 0) {
            put_field(writer, update.huff_offset ? 1U : 0U, 1);
            if (update.huff_offset) {
                put_signed(writer, *update.huff_offset, 15);
            }
        }
        put_field(writer, update.huff_type & 3U, 2);
        put_field(writer, update.huff_lsbs & 0x1FU, 5);
    }
}

}  // namespace iclforge::truehd
