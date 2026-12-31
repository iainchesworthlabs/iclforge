#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "ac4_encode_core.hpp"
#include "ac4_encode_settings.hpp"
#include "ac4_presentations.hpp"
#include "iclforge/ac4/encoder/encoder.hpp"

// forge-gui's AC-4 page (apps/forge/gui/src/ac4_encode_settings.hpp): each choice echoes
// the `forge ac4-encode` token forge's parser reads for it, and builds the
// configuration ac4-encode builds from that token. The Qt Quick suite
// (tst_e2e_ac4.qml) runs the echoed line through forge and compares the
// bytes; this holds the two halves apart so a failure there says which one
// moved.

using forge_gui::Ac4EncodeSettings;

namespace {

std::string joined(const std::vector<std::string>& tokens) {
    std::string out;
    for (const std::string& token : tokens) {
        out += out.empty() ? "" : " ";
        out += token;
    }
    return out;
}

}  // namespace

TEST_CASE("AC-4 page settings at their defaults echo no token", "[gui]") {
    const Ac4EncodeSettings settings;
    CHECK(forge_gui::ac4_cli_tokens(settings, false).empty());
    CHECK(forge_gui::ac4_cli_tokens(settings, true).empty());
    const iclforge::ac4::EncoderConfig config =
        forge_gui::ac4_encoder_config(settings, 2, 48000, 192);
    const iclforge::ac4::EncoderConfig plain{};
    CHECK(config.frame_rate_index == plain.frame_rate_index);
    CHECK(config.rate_mode == plain.rate_mode);
    CHECK(config.codec_mode == plain.codec_mode);
    CHECK(config.iframe_interval == plain.iframe_interval);
    CHECK(config.dialnorm_db == plain.dialnorm_db);
    CHECK_FALSE(config.drc.has_value());
    CHECK_FALSE(config.downmix.has_value());
    CHECK_FALSE(config.dialogue.has_value());
    CHECK_FALSE(config.loudness.has_value());
}

TEST_CASE("each AC-4 page option echoes the token ac4-encode parses", "[gui]") {
    Ac4EncodeSettings s;
    s.frame_rate = 2;  // 25 fps
    s.rate_mode = 1;
    s.codec_mode = 2;
    s.dialnorm_db = 27.25;
    s.loudness = 0;
    s.drc = 1;
    s.centre_level = 5;
    s.surround_level = 5;
    s.preferred_downmix = 2;
    s.dialogue_left = true;
    s.dialogue_centre = true;
    s.dialogue_method = 1;
    s.dialogue_max_gain = 3;
    s.iframe_interval = 12;
    s.crc = false;
    CHECK(joined(forge_gui::ac4_cli_tokens(s, false)) ==
          "frame-rate=25 rate-mode=average codec-mode=aspx dialnorm=27.25 loudness=ebu-r128 "
          "drc=film-light cmixlev=-4.5 surmixlev=off dmixmod=pl2 dialogue-channels=l,c "
          "dialogue-method=mid dialogue-max-gain=12 iframe-interval=12 crc=off");
    // An MP4 sample has no CRC to turn off, and ac4-encode refuses crc= there.
    CHECK(joined(forge_gui::ac4_cli_tokens(s, true)).find("crc=") == std::string::npos);

    Ac4EncodeSettings measured;
    measured.measure_dialnorm = true;
    CHECK(joined(forge_gui::ac4_cli_tokens(measured, false)) == "dialnorm=auto");
    // loudness= measures dialnorm too unless dialnorm= names it, so the page
    // names it whenever loudness= is on.
    Ac4EncodeSettings practice;
    practice.loudness = 6;
    CHECK(joined(forge_gui::ac4_cli_tokens(practice, false)) ==
          "dialnorm=31 loudness=not-indicated");
}

namespace {

// What a line of tokens does to a fresh page, word by word, as a project's options do.
Ac4EncodeSettings applied(const std::vector<std::string>& tokens) {
    Ac4EncodeSettings s;
    for (const std::string& token : tokens) {
        const auto equals = token.find('=');
        REQUIRE(equals != std::string::npos);
        CAPTURE(token);
        REQUIRE(forge_gui::ac4_apply_option(s, token.substr(0, equals), token.substr(equals + 1)) ==
                forge_gui::Ac4OptionResult::kApplied);
    }
    return s;
}

}  // namespace

TEST_CASE("AC-4 page options are read back from the tokens they echo", "[gui]") {
    // Every setting through the other direction: the tokens of the page, applied to a fresh one,
    // are the page, and echo the same tokens - for the channels' encode, with and without a CRC,
    // and for objects.
    Ac4EncodeSettings s;
    s.frame_rate = 2;
    s.rate_mode = 1;
    s.codec_mode = 2;
    s.dialnorm_db = 27.25;
    s.loudness = 0;
    s.drc = 1;
    s.centre_level = 0;
    s.surround_level = 5;
    s.preferred_downmix = 3;
    s.dialogue_left = true;
    s.dialogue_right = true;
    s.dialogue_method = 1;
    s.dialogue_max_gain = 0;
    s.iframe_interval = 7;
    s.crc = false;
    s.object_coding = 1;
    const auto channels = forge_gui::ac4_cli_tokens(s, false);
    const Ac4EncodeSettings back = applied(channels);
    CHECK(forge_gui::ac4_cli_tokens(back, false) == channels);
    CHECK(back.dialnorm_db == 27.25);
    CHECK(back.dialogue_right);
    CHECK_FALSE(back.dialogue_centre);

    // Assigned, not designated: GCC's -Werror=missing-field-initializers refuses a partial one.
    Ac4EncodeSettings object_settings;
    object_settings.dialnorm_db = 24.0;
    object_settings.crc = false;
    object_settings.object_coding = 1;
    const auto objects = forge_gui::ac4_object_cli_tokens(object_settings, false);
    CHECK(joined(objects) == "coding=direct dialnorm=24 crc=off");
    const Ac4EncodeSettings objects_back = applied(objects);
    CHECK(objects_back.object_coding == 1);
    CHECK(objects_back.dialnorm_db == 24.0);
    CHECK_FALSE(objects_back.crc);

    // The page's own keys are the ones listed, and each is one the parser above has a case for.
    for (const std::string_view key : forge_gui::ac4_option_keys()) {
        CAPTURE(key);
        Ac4EncodeSettings scratch;
        CHECK(forge_gui::ac4_apply_option(scratch, key, "not-a-value-of-anything") !=
              forge_gui::Ac4OptionResult::kNotHeld);
    }
}

TEST_CASE("AC-4 page options say what they cannot take and what they have no control for", "[gui]") {
    using forge_gui::Ac4OptionResult;
    Ac4EncodeSettings s;
    // A value the command would refuse, for a key the page holds: nothing changes.
    CHECK(forge_gui::ac4_apply_option(s, "frame-rate", "26") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "dialnorm", "31.8") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "dialnorm", "27.1") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "cmixlev", "1.5") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "dialogue-channels", "l,x") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "dialogue-max-gain", "5") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "iframe-interval", "0") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_apply_option(s, "crc", "maybe") == Ac4OptionResult::kBadValue);
    CHECK(forge_gui::ac4_cli_tokens(s, false).empty());
    // What the command takes and the page has no control for.
    CHECK(forge_gui::ac4_apply_option(s, "lfemix", "-4.5") == Ac4OptionResult::kNotHeld);
    CHECK(forge_gui::ac4_apply_option(s, "programme2-dialnorm", "20") == Ac4OptionResult::kNotHeld);
    CHECK(forge_gui::ac4_apply_option(s, "codec-mode", "scpl") == Ac4OptionResult::kNotHeld);
    CHECK(forge_gui::ac4_apply_option(s, "from-a-newer-forge", "1") == Ac4OptionResult::kNotHeld);
    CHECK(forge_gui::ac4_cli_tokens(s, false).empty());
    // drc=none is the command's way of saying no DRC, which is the page's "Off".
    CHECK(forge_gui::ac4_apply_option(s, "drc", "speech") == Ac4OptionResult::kApplied);
    CHECK(forge_gui::ac4_apply_option(s, "drc", "none") == Ac4OptionResult::kApplied);
    CHECK_FALSE(s.drc.has_value());
}

TEST_CASE("AC-4 page configuration follows its tokens", "[gui]") {
    Ac4EncodeSettings s;
    s.frame_rate = 2;
    s.rate_mode = 2;
    s.codec_mode = 5;
    s.dialnorm_db = 20.5;
    s.drc = 4;
    s.centre_level = 0;
    s.surround_level = 5;
    s.preferred_downmix = 1;
    s.dialogue_right = true;
    s.dialogue_max_gain = 0;
    s.iframe_interval = 48;
    const iclforge::ac4::EncoderConfig c = forge_gui::ac4_encoder_config(s, 6, 48000, 256);
    CHECK(c.channels == 6);
    CHECK(c.sample_rate_hz == 48000);
    CHECK(c.bitrate_kbps == 256);
    CHECK(c.frame_rate_index == 2);
    CHECK(c.rate_mode == iclforge::ac4::RateMode::kVariable);
    CHECK(c.codec_mode == iclforge::ac4::CodecMode::kAspxAcpl3);
    CHECK(c.iframe_interval == 48);
    CHECK(c.dialnorm_db == -20.5);
    REQUIRE(c.drc.has_value());
    CHECK(c.drc->profile == iclforge::ac4::DrcProfile::kSpeech);
    CHECK(c.drc->modes.size() == 4);
    REQUIRE(c.downmix.has_value());
    CHECK(c.downmix->loro_centre_db == 3.0);
    CHECK(std::isinf(c.downmix->loro_surround_db));
    CHECK(c.downmix->preferred == iclforge::ac4::PreferredDownmix::kLtRt);
    CHECK_FALSE(c.downmix->ltrt_centre_db.has_value());
    REQUIRE(c.dialogue.has_value());
    CHECK_FALSE(c.dialogue->left);
    CHECK(c.dialogue->right);
    CHECK_FALSE(c.dialogue->centre);
    CHECK(c.dialogue->max_gain_db == 3);
    CHECK(c.dialogue->method == iclforge::ac4::DialogueMethod::kChannelIndependent);
    CHECK(forge_gui::ac4_loudness_practice(s) == std::nullopt);
}

TEST_CASE("AC-4 page refuses what ac4-encode refuses before reading audio", "[gui]") {
    Ac4EncodeSettings s;
    CHECK_FALSE(forge_gui::ac4_settings_refusal(s, 2, 48000).has_value());
    s.frame_rate = 4;
    CHECK_FALSE(forge_gui::ac4_settings_refusal(s, 2, 48000).has_value());
    REQUIRE(forge_gui::ac4_settings_refusal(s, 2, 44100).has_value());
    CHECK(forge_gui::ac4_settings_refusal(s, 2, 44100)->find("44.1 kHz") != std::string::npos);
    s.frame_rate = forge_gui::kAc4NativeFrameRate;
    s.preferred_downmix = 0;
    REQUIRE(forge_gui::ac4_settings_refusal(s, 2, 48000).has_value());
    CHECK(forge_gui::ac4_settings_refusal(s, 2, 48000)->find("the source is stereo") !=
          std::string::npos);
    CHECK_FALSE(forge_gui::ac4_settings_refusal(s, 6, 48000).has_value());
}

TEST_CASE("AC-4 presentation labels name the position and the channels", "[gui]") {
    constexpr std::size_t kSamples = 2048 * 6;
    std::vector<float> left(kSamples);
    std::vector<float> right(kSamples);
    for (std::size_t i = 0; i < kSamples; ++i) {
        left[i] = 0.25F * static_cast<float>(std::sin(0.05 * static_cast<double>(i)));
        right[i] = left[i];
    }
    const std::vector<std::span<const float>> views{left, right};
    auto encoder = iclforge::ac4::Encoder::create(forge_gui::ac4_encoder_config({}, 2, 48000, 128));
    REQUIRE(encoder.has_value());
    auto frames = encoder->encode(views);
    REQUIRE(frames.has_value());
    const auto packaged = iclforge::apps::package_ac4(*frames, encoder->toc(), false, true);
    REQUIRE(packaged.has_value());
    std::vector<std::byte> stream;
    for (const auto& chunk : packaged->chunks) {
        stream.insert(stream.end(), chunk.begin(), chunk.end());
    }
    const iclforge::ac4::ScanResult scan = iclforge::ac4::scan(stream);
    REQUIRE_FALSE(scan.frames.empty());
    const auto rows = forge_gui::ac4_presentation_rows(scan.frames);
    REQUIRE(rows.size() == 1);
    CHECK(rows.front().index == 0);
    CHECK(rows.front().label.rfind("0: L R", 0) == 0);
    CHECK(rows.front().decodable);
}

TEST_CASE("AC-4 object mode echoes the coding, a dialnorm off 31 and a raw stream's CRC", "[gui]") {
    Ac4EncodeSettings s;
    // At every default the objects' command is plain, whatever the channels' settings hold.
    CHECK(forge_gui::ac4_object_cli_tokens(s, false).empty());
    s.frame_rate = 2;
    s.rate_mode = 1;
    s.loudness = 0;
    s.drc = 1;
    s.dialogue_left = true;
    CHECK(forge_gui::ac4_object_cli_tokens(s, false).empty());
    CHECK_FALSE(forge_gui::ac4_cli_tokens(s, false).empty());

    s = {};
    s.object_coding = 1;
    s.dialnorm_db = 27;
    s.crc = false;
    CHECK(joined(forge_gui::ac4_object_cli_tokens(s, false)) ==
          "coding=direct dialnorm=27 crc=off");
    // An MP4 sample has no CRC to turn off, and atmos-encode refuses crc= there.
    CHECK(joined(forge_gui::ac4_object_cli_tokens(s, true)) == "coding=direct dialnorm=27");
    // Out of range or off the grid, the dialnorm is refused, not echoed.
    s.dialnorm_db = 27.25;
    CHECK(joined(forge_gui::ac4_object_cli_tokens(s, false)) == "coding=direct crc=off");
}

TEST_CASE("AC-4 object mode takes a dialnorm in whole dB, 1 to 31, and no measurement", "[gui]") {
    Ac4EncodeSettings s;
    CHECK(forge_gui::ac4_object_dialnorm(s) == 31);
    CHECK_FALSE(forge_gui::ac4_object_settings_refusal(s).has_value());
    s.dialnorm_db = 1;
    CHECK(forge_gui::ac4_object_dialnorm(s) == 1);
    for (const double db : {0.0, 31.25, 27.5, 32.0}) {
        s.dialnorm_db = db;
        CAPTURE(db);
        CHECK_FALSE(forge_gui::ac4_object_dialnorm(s).has_value());
        const auto refusal = forge_gui::ac4_object_settings_refusal(s);
        REQUIRE(refusal.has_value());
        CHECK(refusal->find("whole dB, 1 to 31") != std::string::npos);
    }
    s.dialnorm_db = 31;
    s.measure_dialnorm = true;
    CHECK_FALSE(forge_gui::ac4_object_dialnorm(s).has_value());
    const auto measured = forge_gui::ac4_object_settings_refusal(s);
    REQUIRE(measured.has_value());
    CHECK(measured->find("no bed to measure") != std::string::npos);
}

TEST_CASE("AC-4 object parameters follow the settings", "[gui]") {
    Ac4EncodeSettings s;
    s.object_coding = 1;
    s.dialnorm_db = 24;
    const auto params = forge_gui::ac4_objects_params(s, 44100, 320);
    CHECK(params.sample_rate_hz == 44100);
    CHECK(params.bitrate_kbps == 320);
    CHECK(params.dialnorm_db == 24.0);
    CHECK(params.coding == iclforge::ac4::ObjectCoding::kDirect);
    s.object_coding = 0;
    CHECK(forge_gui::ac4_objects_params(s, 48000, 192).coding ==
          iclforge::ac4::ObjectCoding::kAjoc);
    // An index off the table is the first, as every choice here reads one.
    s.object_coding = 9;
    CHECK(forge_gui::ac4_objects_params(s, 48000, 192).coding ==
          iclforge::ac4::ObjectCoding::kAjoc);
    CHECK(joined(forge_gui::ac4_object_cli_tokens(s, false)) == "dialnorm=24");
}

TEST_CASE("an output path names an MP4 file by its suffix, as remux does", "[gui]") {
    for (const char* name : {"out.mp4", "dir/take.m4a", "clip.mov", "a b.mp4"}) {
        CAPTURE(name);
        CHECK(iclforge::apps::ac4_output_names_mp4(name));
    }
    for (const char* name : {"out.ac4", "out.mp4.ac4", "mp4", "out.MP4", "", "-"}) {
        CAPTURE(name);
        CHECK_FALSE(iclforge::apps::ac4_output_names_mp4(name));
    }
}

TEST_CASE("a take in AC-4 carries the page's dialnorm and DRC profile", "[gui]") {
    Ac4EncodeSettings s;
    CHECK_FALSE(forge_gui::ac4_take_refusal(s).has_value());
    CHECK(forge_gui::ac4_take_cli_tokens(s).empty());
    CHECK(forge_gui::ac4_take_metadata(s).dialnorm == 31);
    CHECK_FALSE(forge_gui::ac4_take_metadata(s).drc.has_value());

    s.dialnorm_db = 24.0;
    // Each profile in the page's order is the A/52 profile of the same name, which a take's
    // plan holds (take_encoder.hpp).
    for (std::size_t i = 0; i < forge_gui::kAc4DrcProfiles.size(); ++i) {
        s.drc = i;
        const std::string token{forge_gui::kAc4DrcProfiles[i].token};
        CHECK(joined(forge_gui::ac4_take_cli_tokens(s)) == "dialnorm=24 drc=" + token);
        iclforge::ac3::meta::ProfileId named{};
        REQUIRE(iclforge::ac3::meta::parse_profile(token, named));
        const auto meta = forge_gui::ac4_take_metadata(s);
        CHECK(meta.dialnorm == 24);
        REQUIRE(meta.drc.has_value());
        CHECK(meta.drc->boost_ratio == iclforge::ac3::meta::profile(named).boost_ratio);
        CHECK(meta.drc->max_boost_db == iclforge::ac3::meta::profile(named).max_boost_db);
        CHECK(meta.drc->null_low_db == iclforge::ac3::meta::profile(named).null_low_db);
        CHECK(meta.drc->null_high_db == iclforge::ac3::meta::profile(named).null_high_db);
    }
}

TEST_CASE("a take in AC-4 refuses each page choice it has no option for", "[gui]") {
    const auto refused = [](auto change) {
        Ac4EncodeSettings s;
        change(s);
        return forge_gui::ac4_take_refusal(s).has_value();
    };
    CHECK(refused([](auto& s) { s.measure_dialnorm = true; }));
    CHECK(refused([](auto& s) { s.loudness = 0; }));
    CHECK(refused([](auto& s) { s.dialnorm_db = 24.5; }));
    CHECK(refused([](auto& s) { s.frame_rate = 2; }));
    CHECK(refused([](auto& s) { s.rate_mode = 1; }));
    CHECK(refused([](auto& s) { s.codec_mode = 2; }));
    CHECK(refused([](auto& s) { s.iframe_interval = 12; }));
    CHECK(refused([](auto& s) { s.dialogue_left = true; }));
    CHECK(refused([](auto& s) { s.crc = false; }));
    CHECK_FALSE(refused([](auto& s) { s.dialnorm_db = 1.0; }));
}

TEST_CASE("AC-4 layouts name the experimental tool each needs", "[gui]") {
    Ac4EncodeSettings s;
    for (const std::size_t channels : {1U, 2U, 5U, 6U, 9U, 10U}) {
        CAPTURE(channels);
        CHECK(forge_gui::ac4_source_speakers(s, channels).size() == channels);
        CHECK_FALSE(forge_gui::ac4_settings_refusal(s, channels, 48000).has_value());
    }
    struct Row {
        std::size_t channels;
        const char* token;
    };
    s.seven_x = 2;
    for (const Row row :
         {Row{3, "experimental=three-zero"}, Row{7, "experimental=7x-top-front"},
          Row{8, "experimental=7x-top-front"}, Row{12, "experimental=back-pair"},
          Row{14, "experimental=nine-x-4"}, Row{24, "experimental=twenty-two-two"}}) {
        CAPTURE(row.channels);
        const std::vector<forge_gui::Ac4SourceShape> source{
            {.name = "a.wav", .channels = row.channels}};
        s.experimental_layouts = false;
        CHECK(forge_gui::ac4_settings_refusal(s, row.channels, 48000).has_value());
        CHECK(forge_gui::ac4_source_tokens(s, source).empty());
        s.experimental_layouts = true;
        CHECK_FALSE(forge_gui::ac4_settings_refusal(s, row.channels, 48000).has_value());
        CHECK(joined(forge_gui::ac4_source_tokens(s, source)) == row.token);
    }
    CHECK(forge_gui::ac4_settings_refusal(s, 4, 48000).has_value());
}

TEST_CASE("AC-4 substreams and presentations read back from their tokens", "[gui]") {
    Ac4EncodeSettings s;
    s.experimental_layouts = true;
    s.seven_x = 1;
    s.substreams = {{.content = 1, .language = "", .bitrate_kbps = 0},
                    {.content = 4, .language = "en-AU", .bitrate_kbps = 64}};
    s.presentations.push_back(
        {.substreams = {1, 2}, .config = 1, .name = "", .dialnorm_db = 24.25});
    s.presentations.push_back(
        {.substreams = {1}, .config = 0, .name = "Music only", .dialnorm_db = std::nullopt});
    const std::vector<forge_gui::Ac4SourceShape> sources{{.name = "me.wav", .channels = 8},
                                                         {.name = "talk.wav", .channels = 1}};
    const auto tokens = forge_gui::ac4_source_tokens(s, sources);
    CHECK(joined(tokens) ==
          "experimental=7x-wide substream1-content=music-and-effects substream2=talk.wav "
          "substream2-content=dialogue substream2-language=en-AU substream2-bitrate=64 "
          "presentation1=1,2 presentation1-config=0 presentation1-dialnorm=24.25 "
          "presentation2=1 presentation2-name=Music only");

    // What a project keeps, applied to fresh settings, is the same settings.
    Ac4EncodeSettings back;
    const auto kept = forge_gui::ac4_source_tokens(s, sources, false);
    for (const std::string& token : kept) {
        CAPTURE(token);
        const std::size_t equals = token.find('=');
        CHECK(
            forge_gui::ac4_apply_option(back, token.substr(0, equals), token.substr(equals + 1)) ==
            forge_gui::Ac4OptionResult::kApplied);
    }
    CHECK(forge_gui::ac4_source_tokens(back, sources) == tokens);

    const std::array<std::size_t, 2> channels{8, 1};
    const auto config = forge_gui::ac4_encoder_config(s, channels, 48000, 512);
    REQUIRE(config.substreams.size() == 2);
    CHECK(config.experimental.seven_x == iclforge::ac4::AdditionalPair::kWide);
    CHECK(config.substreams[1].channels == 1);
    CHECK(config.substreams[1].bitrate_kbps == 64);
    CHECK(config.substreams[1].language == "en-AU");
    REQUIRE(config.presentations.size() == 2);
    CHECK(config.presentations[0].substreams == std::vector<int>{0, 1});
    CHECK(config.presentations[0].config == 0);
    CHECK(config.presentations[0].dialnorm_db == -24.25);
    CHECK_FALSE(config.presentations[1].config.has_value());

    using forge_gui::Ac4OptionResult;
    const auto apply = [](std::string_view key, std::string_view value) {
        Ac4EncodeSettings scratch;
        return forge_gui::ac4_apply_option(scratch, key, value);
    };
    CHECK(apply("substream2-content", "speech") == Ac4OptionResult::kBadValue);
    CHECK(apply("substream2-language", "en_AU") == Ac4OptionResult::kBadValue);
    CHECK(apply("substream2-bitrate", "0") == Ac4OptionResult::kBadValue);
    CHECK(apply("substream2-pan", "30") == Ac4OptionResult::kNotHeld);
    CHECK(apply("substream2", "talk.wav") == Ac4OptionResult::kNotHeld);
    CHECK(apply("substream0-content", "main") == Ac4OptionResult::kNotHeld);
    CHECK(apply("presentation1", "1,,2") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1", "0") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1-config", "4") == Ac4OptionResult::kNotHeld);
    CHECK(apply("presentation1-config", "8") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1-gains", "0,2") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1-gains", "0,") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1-main-gain", "1") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1-emdf", "0:ff") == Ac4OptionResult::kBadValue);
    CHECK(apply("substream1-emdf", "1:abc") == Ac4OptionResult::kBadValue);
    CHECK(apply("presentation1-pan", "30") == Ac4OptionResult::kNotHeld);
    CHECK(apply("dialogue-stem", "") == Ac4OptionResult::kBadValue);
    CHECK(apply("dialogue-method", "side") == Ac4OptionResult::kBadValue);
    CHECK(apply("experimental", "back-pair,acpl") == Ac4OptionResult::kNotHeld);
}

TEST_CASE("AC-4 stems, EMDF payloads and presentation gains read back from their tokens", "[gui]") {
    Ac4EncodeSettings s;
    s.dialogue_stem = "/work/talk stem.wav";
    s.dialogue_method = 2;
    s.substreams.resize(2);
    s.substreams[1].emdf = *forge_gui::ac4_emdf_list("3:0a0B 9:");
    forge_gui::Ac4PresentationSettings p;
    p.substreams = {1, 2};
    p.config = 2;
    p.gains_db = *forge_gui::ac4_cut_gains("0, -2.5");
    p.main_db = -3.0;
    p.main_centre_db = forge_gui::ac4_cut_gain("off");
    p.main_front_db = -6.0;
    p.emdf = *forge_gui::ac4_emdf_list("4:ff");
    s.presentations.push_back(p);
    const std::vector<forge_gui::Ac4SourceShape> sources{{.name = "main.wav", .channels = 6},
                                                         {.name = "ad.wav", .channels = 1}};
    CHECK(joined(forge_gui::ac4_cli_tokens(s, false)) ==
          "dialogue-stem=/work/talk stem.wav dialogue-method=cross");
    CHECK(joined(forge_gui::ac4_source_tokens(s, sources, false)) ==
          "substream2-emdf=3:0a0b substream2-emdf=9: presentation1=1,2 presentation1-config=2 "
          "presentation1-gains=0,-2.5 presentation1-main-gain=-3 "
          "presentation1-main-centre-gain=off presentation1-main-front-gain=-6 "
          "presentation1-emdf=4:ff");

    Ac4EncodeSettings back;
    auto tokens = forge_gui::ac4_cli_tokens(s, false);
    for (const std::string& token : forge_gui::ac4_source_tokens(s, sources, false)) {
        tokens.push_back(token);
    }
    for (const std::string& token : tokens) {
        CAPTURE(token);
        const std::size_t equals = token.find('=');
        CHECK(
            forge_gui::ac4_apply_option(back, token.substr(0, equals), token.substr(equals + 1)) ==
            forge_gui::Ac4OptionResult::kApplied);
    }
    CHECK(forge_gui::ac4_cli_tokens(back, false) == forge_gui::ac4_cli_tokens(s, false));
    CHECK(forge_gui::ac4_source_tokens(back, sources) == forge_gui::ac4_source_tokens(s, sources));

    const std::array<std::size_t, 2> channels{6, 1};
    const auto config = forge_gui::ac4_encoder_config(s, channels, 48000, 512);
    REQUIRE(config.substreams.size() == 2);
    const auto& dialogue = config.substreams[0].dialogue;
    REQUIRE(dialogue.has_value());
    CHECK(dialogue->source == iclforge::ac4::DialogueSource::kStem);
    CHECK(dialogue->method == iclforge::ac4::DialogueMethod::kCrossChannel);
    // A stem with no channel named is for each of L, R and C that the source has.
    CHECK(dialogue->left);
    CHECK(dialogue->right);
    CHECK(dialogue->centre);
    REQUIRE(config.substreams[1].emdf.size() == 2);
    CHECK(config.substreams[1].emdf[0].id == 3);
    CHECK(config.substreams[1].emdf[0].bytes == std::vector<std::uint8_t>{0x0A, 0x0B});
    CHECK(config.substreams[1].emdf[1].bytes.empty());
    REQUIRE(config.presentations.size() == 1);
    CHECK(config.presentations[0].gains_db == std::vector<double>{0.0, -2.5});
    REQUIRE(config.presentations[0].associated.has_value());
    CHECK(config.presentations[0].associated->main_db == -3.0);
    CHECK(config.presentations[0].associated->main_front_db == -6.0);
    CHECK(config.presentations[0].emdf.size() == 1);

    CHECK_FALSE(forge_gui::ac4_settings_refusal(s, channels, 48000).has_value());
    s.dialogue_stem.clear();
    s.dialogue_centre = true;
    CHECK(forge_gui::ac4_settings_refusal(s, channels, 48000).value_or("").find("stem") !=
          std::string::npos);

    CHECK_FALSE(forge_gui::ac4_emdf_list("1:0a 2").has_value());
    CHECK_FALSE(forge_gui::ac4_cut_gains("0,,1").has_value());
    CHECK(forge_gui::ac4_emdf_list("  ")->empty());
}

TEST_CASE("AC-4 sources are refused for what several substreams cannot say", "[gui]") {
    const std::array<std::size_t, 2> channels{6, 1};
    Ac4EncodeSettings s;
    const auto why = [&] {
        return forge_gui::ac4_settings_refusal(s, channels, 48000).value_or("");
    };
    CHECK(why().find("need a presentation") != std::string::npos);
    s.presentations.push_back(
        {.substreams = {1, 3}, .config = 1, .name = "", .dialnorm_db = std::nullopt});
    CHECK(why().find("names substream 3") != std::string::npos);
    s.presentations[0].substreams = {1, 2};
    CHECK(why().empty());
    s.measure_dialnorm = true;
    CHECK(why().find("one programme") != std::string::npos);
}
