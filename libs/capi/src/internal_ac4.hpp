#pragma once

// AC-4's own slice of internal.hpp: the iclforge::ac4:: includes, the enum-ordinal
// contract with iclforge_c/iclforge.h's AC-4 section, the opaque handle
// definitions behind iclforge_ac4_decoder_t and its neighbours (global scope,
// like every other opaque handle definition in internal.hpp - it completes
// the incomplete type the public header forward-declares, also at global
// scope), and the to_cpp()/from_cpp() pairs ac4.cpp and ac4_encoder.cpp share
// (in namespace iclforge_c, alongside their non-AC-4 neighbours). Split out
// because iclforge.h's AC-4 declarations are always present (see that
// header's own comment) but the iclforge::ac4:: C++ types behind them are only when
// ICLFORGE_BUILD_AC4 is on: this header is included only from the "present"
// translation units (ac4.cpp, ac4_encoder.cpp), which CMake compiles only
// then (libs/capi/CMakeLists.txt). ac4_absent.cpp, compiled the other way,
// never includes it and never names an iclforge::ac4:: type - every opaque handle it
// touches stays an incomplete pointer, which is all a NULL comparison or a
// pass-through needs.

#include "internal.hpp"

#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4/encoder/encoder.hpp"

#include "iclforge/ac4/io/content_signature.hpp"

// The C outcome enum is iclforge::ac4::VerifyOutcome, one for one, in its order.
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kValid) ==
              ICLFORGE_AC4_SIGNATURE_VALID);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kUntrusted) ==
              ICLFORGE_AC4_SIGNATURE_UNTRUSTED);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kNoSignature) ==
              ICLFORGE_AC4_SIGNATURE_NONE);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kUnreadable) ==
              ICLFORGE_AC4_SIGNATURE_UNREADABLE);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kChainRejected) ==
              ICLFORGE_AC4_SIGNATURE_CHAIN_REJECTED);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kSignatureInvalid) ==
              ICLFORGE_AC4_SIGNATURE_INVALID);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kContentAltered) ==
              ICLFORGE_AC4_SIGNATURE_CONTENT_ALTERED);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kMetadataAltered) ==
              ICLFORGE_AC4_SIGNATURE_METADATA_ALTERED);
static_assert(static_cast<int>(iclforge::ac4::VerifyOutcome::kRefusedByPolicy) ==
              ICLFORGE_AC4_SIGNATURE_REFUSED_BY_POLICY);

// --- enum-ordinal contract (global scope, matching internal.hpp's own
// non-AC-4 static_asserts above the point its namespace iclforge_c opens) ---

static_assert(static_cast<int>(iclforge::ac4::Speaker::kLeft) == ICLFORGE_AC4_SPEAKER_LEFT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kRight) == ICLFORGE_AC4_SPEAKER_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kCentre) == ICLFORGE_AC4_SPEAKER_CENTRE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kLfe) == ICLFORGE_AC4_SPEAKER_LFE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kLeftSurround) ==
              ICLFORGE_AC4_SPEAKER_LEFT_SURROUND);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kRightSurround) == ICLFORGE_AC4_SPEAKER_RIGHT_SURROUND);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kLeftBack) ==
              ICLFORGE_AC4_SPEAKER_LEFT_BACK);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kRightBack) ==
              ICLFORGE_AC4_SPEAKER_RIGHT_BACK);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kLeftWide) ==
              ICLFORGE_AC4_SPEAKER_LEFT_WIDE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kRightWide) ==
              ICLFORGE_AC4_SPEAKER_RIGHT_WIDE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopFrontLeft) ==
              ICLFORGE_AC4_SPEAKER_TOP_FRONT_LEFT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopFrontRight) ==
              ICLFORGE_AC4_SPEAKER_TOP_FRONT_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopBackLeft) ==
              ICLFORGE_AC4_SPEAKER_TOP_BACK_LEFT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopBackRight) ==
              ICLFORGE_AC4_SPEAKER_TOP_BACK_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopSideLeft) ==
              ICLFORGE_AC4_SPEAKER_TOP_SIDE_LEFT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopSideRight) ==
              ICLFORGE_AC4_SPEAKER_TOP_SIDE_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kLfe2) == ICLFORGE_AC4_SPEAKER_LFE2);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kLeftScreen) ==
              ICLFORGE_AC4_SPEAKER_LEFT_SCREEN);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kRightScreen) ==
              ICLFORGE_AC4_SPEAKER_RIGHT_SCREEN);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopFrontCentre) ==
              ICLFORGE_AC4_SPEAKER_TOP_FRONT_CENTRE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopBackCentre) ==
              ICLFORGE_AC4_SPEAKER_TOP_BACK_CENTRE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kTopCentre) ==
              ICLFORGE_AC4_SPEAKER_TOP_CENTRE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kBottomFrontLeft) ==
              ICLFORGE_AC4_SPEAKER_BOTTOM_FRONT_LEFT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kBottomFrontRight) ==
              ICLFORGE_AC4_SPEAKER_BOTTOM_FRONT_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kBottomFrontCentre) ==
              ICLFORGE_AC4_SPEAKER_BOTTOM_FRONT_CENTRE);
static_assert(static_cast<int>(iclforge::ac4::Speaker::kCentreBack) ==
              ICLFORGE_AC4_SPEAKER_CENTRE_BACK);

static_assert(static_cast<int>(iclforge::ac4::ObjectKind::kBed) == ICLFORGE_AC4_OBJECT_BED);
static_assert(static_cast<int>(iclforge::ac4::ObjectKind::kDyn) == ICLFORGE_AC4_OBJECT_DYN);
static_assert(static_cast<int>(iclforge::ac4::ObjectKind::kIsf) == ICLFORGE_AC4_OBJECT_ISF);

static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::kAsCoded) ==
              ICLFORGE_AC4_DOWNMIX_AS_CODED);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::k5X) == ICLFORGE_AC4_DOWNMIX_5X);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::kStereo) ==
              ICLFORGE_AC4_DOWNMIX_STEREO);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::kLoRo) == ICLFORGE_AC4_DOWNMIX_LORO);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::kLtRt) == ICLFORGE_AC4_DOWNMIX_LTRT);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::kMono) == ICLFORGE_AC4_DOWNMIX_MONO);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::k7X4) == ICLFORGE_AC4_DOWNMIX_7X4);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::k7X2) == ICLFORGE_AC4_DOWNMIX_7X2);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::k7X0) == ICLFORGE_AC4_DOWNMIX_7X0);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::k5X4) == ICLFORGE_AC4_DOWNMIX_5X4);
static_assert(static_cast<int>(iclforge::ac4::DownmixTarget::k5X2) == ICLFORGE_AC4_DOWNMIX_5X2);

static_assert(static_cast<int>(iclforge::ac4::DrcMode::kOff) == ICLFORGE_AC4_DRC_OFF);
static_assert(static_cast<int>(iclforge::ac4::DrcMode::kDefault) == ICLFORGE_AC4_DRC_DEFAULT);
static_assert(static_cast<int>(iclforge::ac4::DrcMode::kHomeTheatre) ==
              ICLFORGE_AC4_DRC_HOME_THEATRE);
static_assert(static_cast<int>(iclforge::ac4::DrcMode::kFlatPanelTv) ==
              ICLFORGE_AC4_DRC_FLAT_PANEL_TV);
static_assert(static_cast<int>(iclforge::ac4::DrcMode::kPortableSpeakers) ==
              ICLFORGE_AC4_DRC_PORTABLE_SPEAKERS);
static_assert(static_cast<int>(iclforge::ac4::DrcMode::kPortableHeadphones) ==
              ICLFORGE_AC4_DRC_PORTABLE_HEADPHONES);

static_assert(static_cast<int>(iclforge::ac4::DecodingMode::kFull) == ICLFORGE_AC4_DECODING_FULL);
static_assert(static_cast<int>(iclforge::ac4::DecodingMode::kCore) == ICLFORGE_AC4_DECODING_CORE);

static_assert(static_cast<int>(iclforge::ac4::ConcealmentPolicy::kNone) ==
              ICLFORGE_AC4_CONCEALMENT_NONE);
static_assert(static_cast<int>(iclforge::ac4::ConcealmentPolicy::kRepeatFade) ==
              ICLFORGE_AC4_CONCEALMENT_REPEAT_FADE);
static_assert(static_cast<int>(iclforge::ac4::ConcealmentPolicy::kMute) ==
              ICLFORGE_AC4_CONCEALMENT_MUTE);

static_assert(static_cast<int>(iclforge::ac4::ConcealmentAction::kRepeatFade) ==
              ICLFORGE_AC4_CONCEALMENT_ACTION_REPEAT_FADE);
static_assert(static_cast<int>(iclforge::ac4::ConcealmentAction::kMute) ==
              ICLFORGE_AC4_CONCEALMENT_ACTION_MUTE);

static_assert(static_cast<int>(iclforge::ac4::AssociatedType::kAny) == ICLFORGE_AC4_ASSOCIATED_ANY);
static_assert(static_cast<int>(iclforge::ac4::AssociatedType::kAudioDescription) ==
              ICLFORGE_AC4_ASSOCIATED_AUDIO_DESCRIPTION);
static_assert(static_cast<int>(iclforge::ac4::AssociatedType::kAudioDescriptionSubtitles) ==
              ICLFORGE_AC4_ASSOCIATED_AUDIO_DESCRIPTION_SUBTITLES);
static_assert(static_cast<int>(iclforge::ac4::AssociatedType::kSpokenSubtitles) ==
              ICLFORGE_AC4_ASSOCIATED_SPOKEN_SUBTITLES);
static_assert(static_cast<int>(iclforge::ac4::AssociatedType::kEmergencyInformation) ==
              ICLFORGE_AC4_ASSOCIATED_EMERGENCY_INFORMATION);

static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAuto) == ICLFORGE_AC4_CODEC_AUTO);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kSimple) == ICLFORGE_AC4_CODEC_SIMPLE);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAspx) == ICLFORGE_AC4_CODEC_ASPX);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAspxAcpl1) ==
              ICLFORGE_AC4_CODEC_ASPX_ACPL1);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAspxAcpl2) ==
              ICLFORGE_AC4_CODEC_ASPX_ACPL2);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAspxAcpl3) ==
              ICLFORGE_AC4_CODEC_ASPX_ACPL3);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kScpl) == ICLFORGE_AC4_CODEC_SCPL);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAspxScpl) ==
              ICLFORGE_AC4_CODEC_ASPX_SCPL);
static_assert(static_cast<int>(iclforge::ac4::CodecMode::kAspxAjcc) ==
              ICLFORGE_AC4_CODEC_ASPX_AJCC);

static_assert(static_cast<int>(iclforge::ac4::RateMode::kConstant) == ICLFORGE_AC4_RATE_CONSTANT);
static_assert(static_cast<int>(iclforge::ac4::RateMode::kAverage) == ICLFORGE_AC4_RATE_AVERAGE);
static_assert(static_cast<int>(iclforge::ac4::RateMode::kVariable) == ICLFORGE_AC4_RATE_VARIABLE);

static_assert(static_cast<int>(iclforge::ac4::BedChannel::kLeft) == ICLFORGE_AC4_BED_LEFT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kRight) == ICLFORGE_AC4_BED_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kCentre) == ICLFORGE_AC4_BED_CENTRE);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kLeftSurround) ==
              ICLFORGE_AC4_BED_LEFT_SURROUND);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kRightSurround) ==
              ICLFORGE_AC4_BED_RIGHT_SURROUND);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kLeftBack) == ICLFORGE_AC4_BED_LEFT_BACK);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kRightBack) ==
              ICLFORGE_AC4_BED_RIGHT_BACK);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kTopFrontLeft) ==
              ICLFORGE_AC4_BED_TOP_FRONT_LEFT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kTopFrontRight) ==
              ICLFORGE_AC4_BED_TOP_FRONT_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kTopSideLeft) ==
              ICLFORGE_AC4_BED_TOP_SIDE_LEFT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kTopSideRight) ==
              ICLFORGE_AC4_BED_TOP_SIDE_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kTopBackLeft) ==
              ICLFORGE_AC4_BED_TOP_BACK_LEFT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kTopBackRight) ==
              ICLFORGE_AC4_BED_TOP_BACK_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kLeftWide) == ICLFORGE_AC4_BED_LEFT_WIDE);
static_assert(static_cast<int>(iclforge::ac4::BedChannel::kRightWide) ==
              ICLFORGE_AC4_BED_RIGHT_WIDE);

static_assert(static_cast<int>(iclforge::ac4::ObjectCoding::kAjoc) ==
              ICLFORGE_AC4_OBJECT_CODING_AJOC);
static_assert(static_cast<int>(iclforge::ac4::ObjectCoding::kDirect) ==
              ICLFORGE_AC4_OBJECT_CODING_DIRECT);

static_assert(static_cast<int>(iclforge::ac4::AjocDownmix::kComputed) ==
              ICLFORGE_AC4_AJOC_DOWNMIX_COMPUTED);
static_assert(static_cast<int>(iclforge::ac4::AjocDownmix::kStatic50) ==
              ICLFORGE_AC4_AJOC_DOWNMIX_STATIC_50);
static_assert(static_cast<int>(iclforge::ac4::AjocDownmix::kStatic51) ==
              ICLFORGE_AC4_AJOC_DOWNMIX_STATIC_51);

static_assert(static_cast<int>(iclforge::ac4::AdditionalPair::kNone) == ICLFORGE_AC4_PAIR_NONE);
static_assert(static_cast<int>(iclforge::ac4::AdditionalPair::kBack) == ICLFORGE_AC4_PAIR_BACK);
static_assert(static_cast<int>(iclforge::ac4::AdditionalPair::kWide) == ICLFORGE_AC4_PAIR_WIDE);
static_assert(static_cast<int>(iclforge::ac4::AdditionalPair::kTopFront) ==
              ICLFORGE_AC4_PAIR_TOP_FRONT);

static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kNotIndicated) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kAtscA85) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_ATSC_A85);
static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kEbuR128) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_EBU_R128);
static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kAribTrB32) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_ARIB_TR_B32);
static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kFreeTvOp59) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_FREETV_OP59);
static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kManual) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_MANUAL);
static_assert(static_cast<int>(iclforge::ac4::LoudnessPractice::kConsumerLeveller) ==
              ICLFORGE_AC4_LOUDNESS_PRACTICE_CONSUMER_LEVELLER);

static_assert(static_cast<int>(iclforge::ac4::DialogueGating::kNotIndicated) ==
              ICLFORGE_AC4_GATING_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac4::DialogueGating::kCentreOrLeftRight) ==
              ICLFORGE_AC4_GATING_CENTRE_OR_LEFT_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::DialogueGating::kLeftCentreRight) ==
              ICLFORGE_AC4_GATING_LEFT_CENTRE_RIGHT);
static_assert(static_cast<int>(iclforge::ac4::DialogueGating::kManual) ==
              ICLFORGE_AC4_GATING_MANUAL);

static_assert(static_cast<int>(iclforge::ac4::DrcProfile::kNone) == ICLFORGE_AC4_DRC_PROFILE_NONE);
static_assert(static_cast<int>(iclforge::ac4::DrcProfile::kFilmStandard) ==
              ICLFORGE_AC4_DRC_PROFILE_FILM_STANDARD);
static_assert(static_cast<int>(iclforge::ac4::DrcProfile::kFilmLight) ==
              ICLFORGE_AC4_DRC_PROFILE_FILM_LIGHT);
static_assert(static_cast<int>(iclforge::ac4::DrcProfile::kMusicStandard) ==
              ICLFORGE_AC4_DRC_PROFILE_MUSIC_STANDARD);
static_assert(static_cast<int>(iclforge::ac4::DrcProfile::kMusicLight) ==
              ICLFORGE_AC4_DRC_PROFILE_MUSIC_LIGHT);
static_assert(static_cast<int>(iclforge::ac4::DrcProfile::kSpeech) ==
              ICLFORGE_AC4_DRC_PROFILE_SPEECH);

static_assert(static_cast<int>(iclforge::ac4::PreferredDownmix::kNotIndicated) ==
              ICLFORGE_AC4_PREFERRED_DOWNMIX_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac4::PreferredDownmix::kLoRo) ==
              ICLFORGE_AC4_PREFERRED_DOWNMIX_LORO);
static_assert(static_cast<int>(iclforge::ac4::PreferredDownmix::kLtRt) ==
              ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT);
static_assert(static_cast<int>(iclforge::ac4::PreferredDownmix::kLtRtProLogicII) ==
              ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT_PLII);

static_assert(static_cast<int>(iclforge::ac4::HeightDownmix::kFront) ==
              ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT);
static_assert(static_cast<int>(iclforge::ac4::HeightDownmix::kSurround) ==
              ICLFORGE_AC4_HEIGHT_DOWNMIX_SURROUND);
static_assert(static_cast<int>(iclforge::ac4::HeightDownmix::kFrontAndSurround) ==
              ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT_AND_SURROUND);

static_assert(static_cast<int>(iclforge::ac4::DialogueSource::kMarkedChannels) ==
              ICLFORGE_AC4_DIALOGUE_SOURCE_MARKED_CHANNELS);
static_assert(static_cast<int>(iclforge::ac4::DialogueSource::kStem) ==
              ICLFORGE_AC4_DIALOGUE_SOURCE_STEM);

static_assert(static_cast<int>(iclforge::ac4::DialogueMethod::kChannelIndependent) ==
              ICLFORGE_AC4_DIALOGUE_METHOD_CHANNEL_INDEPENDENT);
static_assert(static_cast<int>(iclforge::ac4::DialogueMethod::kMid) ==
              ICLFORGE_AC4_DIALOGUE_METHOD_MID);
static_assert(static_cast<int>(iclforge::ac4::DialogueMethod::kCrossChannel) ==
              ICLFORGE_AC4_DIALOGUE_METHOD_CROSS_CHANNEL);

static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kCompleteMain) ==
              ICLFORGE_AC4_CONTENT_COMPLETE_MAIN);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kMusicAndEffects) ==
              ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kVisuallyImpaired) ==
              ICLFORGE_AC4_CONTENT_VISUALLY_IMPAIRED);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kHearingImpaired) ==
              ICLFORGE_AC4_CONTENT_HEARING_IMPAIRED);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kDialogue) ==
              ICLFORGE_AC4_CONTENT_DIALOGUE);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kCommentary) ==
              ICLFORGE_AC4_CONTENT_COMMENTARY);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kEmergency) ==
              ICLFORGE_AC4_CONTENT_EMERGENCY);
static_assert(static_cast<int>(iclforge::ac4::ContentClassifier::kVoiceOver) ==
              ICLFORGE_AC4_CONTENT_VOICE_OVER);

// --- opaque handle definitions (global scope, matching internal.hpp's own
// non-AC-4 ones - iclforge_ac4_decoder_t and its neighbours are forward-
// declared at global scope in iclforge.h, so what completes them lives there
// too) ---

struct iclforge_ac4_decoder {
    explicit iclforge_ac4_decoder(const iclforge::ac4::DecoderConfig& config) : impl(config) {}
    iclforge::ac4::Decoder impl;
};

struct iclforge_ac4_decoded_frame {
    iclforge::ac4::DecodedFrame data;
};

struct iclforge_ac4_encoder {
    // iclforge::ac4::Encoder has no public constructor (only the static create() this
    // library's iclforge_ac4_encoder_create() calls) but is move-constructible,
    // so this takes ownership by move rather than constructing in place the
    // way iclforge_encoder/iclforge_eac3_encoder above do.
    explicit iclforge_ac4_encoder(iclforge::ac4::Encoder&& encoder) : impl(std::move(encoder)) {}
    iclforge::ac4::Encoder impl;
};

struct iclforge_ac4_encoded_frame {
    iclforge::ac4::EncodedFrame data;
};

// An owned copy of iclforge::ac4::Encoder::toc()'s result - see
// iclforge_ac4_encoder_toc()'s own comment in iclforge.h.
struct iclforge_ac4_toc {
    iclforge::ac4::Toc data;
};

namespace iclforge_c {

[[nodiscard]] inline iclforge_ac4_speaker_t from_cpp(iclforge::ac4::Speaker speaker) {
    return static_cast<iclforge_ac4_speaker_t>(speaker);
}
[[nodiscard]] inline iclforge_ac4_object_kind_t from_cpp(iclforge::ac4::ObjectKind kind) {
    return static_cast<iclforge_ac4_object_kind_t>(kind);
}
[[nodiscard]] inline iclforge::ac4::DownmixTarget to_cpp(iclforge_ac4_downmix_target_t target) {
    return static_cast<iclforge::ac4::DownmixTarget>(target);
}
[[nodiscard]] inline iclforge_ac4_downmix_target_t from_cpp(iclforge::ac4::DownmixTarget target) {
    return static_cast<iclforge_ac4_downmix_target_t>(target);
}
[[nodiscard]] inline iclforge::ac4::DrcMode to_cpp(iclforge_ac4_drc_mode_t mode) {
    return static_cast<iclforge::ac4::DrcMode>(mode);
}
[[nodiscard]] inline iclforge_ac4_drc_mode_t from_cpp(iclforge::ac4::DrcMode mode) {
    return static_cast<iclforge_ac4_drc_mode_t>(mode);
}
[[nodiscard]] inline iclforge::ac4::DecodingMode to_cpp(iclforge_ac4_decoding_mode_t mode) {
    return static_cast<iclforge::ac4::DecodingMode>(mode);
}
[[nodiscard]] inline iclforge::ac4::ConcealmentPolicy to_cpp(
    iclforge_ac4_concealment_policy_t policy) {
    return static_cast<iclforge::ac4::ConcealmentPolicy>(policy);
}
[[nodiscard]] inline iclforge_ac4_concealment_policy_t from_cpp(
    iclforge::ac4::ConcealmentPolicy policy) {
    return static_cast<iclforge_ac4_concealment_policy_t>(policy);
}
[[nodiscard]] inline iclforge_ac4_concealment_action_t from_cpp(
    iclforge::ac4::ConcealmentAction action) {
    return static_cast<iclforge_ac4_concealment_action_t>(action);
}
[[nodiscard]] inline iclforge::ac4::AssociatedType to_cpp(iclforge_ac4_associated_type_t type) {
    return static_cast<iclforge::ac4::AssociatedType>(type);
}
[[nodiscard]] inline iclforge::ac4::CodecMode to_cpp(iclforge_ac4_codec_mode_t mode) {
    return static_cast<iclforge::ac4::CodecMode>(mode);
}
[[nodiscard]] inline iclforge_ac4_codec_mode_t from_cpp(iclforge::ac4::CodecMode mode) {
    return static_cast<iclforge_ac4_codec_mode_t>(mode);
}
[[nodiscard]] inline iclforge::ac4::RateMode to_cpp(iclforge_ac4_rate_mode_t mode) {
    return static_cast<iclforge::ac4::RateMode>(mode);
}
[[nodiscard]] inline iclforge_ac4_rate_mode_t from_cpp(iclforge::ac4::RateMode mode) {
    return static_cast<iclforge_ac4_rate_mode_t>(mode);
}

[[nodiscard]] inline iclforge_ac4_bed_channel_t from_cpp(iclforge::ac4::BedChannel channel) {
    return static_cast<iclforge_ac4_bed_channel_t>(channel);
}
[[nodiscard]] inline iclforge::ac4::ObjectCoding to_cpp(iclforge_ac4_object_coding_t coding) {
    return static_cast<iclforge::ac4::ObjectCoding>(coding);
}
[[nodiscard]] inline iclforge::ac4::AjocDownmix to_cpp(iclforge_ac4_ajoc_downmix_t downmix) {
    return static_cast<iclforge::ac4::AjocDownmix>(downmix);
}
[[nodiscard]] inline iclforge::ac4::AdditionalPair to_cpp(iclforge_ac4_additional_pair_t pair) {
    return static_cast<iclforge::ac4::AdditionalPair>(pair);
}
[[nodiscard]] inline iclforge_ac4_additional_pair_t from_cpp(iclforge::ac4::AdditionalPair pair) {
    return static_cast<iclforge_ac4_additional_pair_t>(pair);
}

// The new enumerations' values as iclforge.h defines them, for the boundary
// checks ac4_encoder.cpp makes on what a caller hands in: a C enumeration can
// hold any int, and the encoder's own refusal_reason() speaks only of
// configurations it can be asked about. They read the stored int and never the
// enumeration (internal.hpp's stored_value()).
[[nodiscard]] inline bool valid(const iclforge_ac4_bed_channel_t& channel) {
    // Table 66's codes: 3 is not a loudspeaker a bed object can name.
    const int code = stored_value(channel);
    return code >= 0 && code <= static_cast<int>(ICLFORGE_AC4_BED_RIGHT_WIDE) && code != 3;
}
[[nodiscard]] inline bool valid(const iclforge_ac4_object_coding_t& coding) {
    const int code = stored_value(coding);
    return code == static_cast<int>(ICLFORGE_AC4_OBJECT_CODING_AJOC) ||
           code == static_cast<int>(ICLFORGE_AC4_OBJECT_CODING_DIRECT);
}
[[nodiscard]] inline bool valid(const iclforge_ac4_ajoc_downmix_t& downmix) {
    const int code = stored_value(downmix);
    return code >= 0 && code <= static_cast<int>(ICLFORGE_AC4_AJOC_DOWNMIX_STATIC_51);
}
[[nodiscard]] inline bool valid(const iclforge_ac4_additional_pair_t& pair) {
    const int code = stored_value(pair);
    return code >= 0 && code <= static_cast<int>(ICLFORGE_AC4_PAIR_TOP_FRONT);
}

// iclforge::ac4::ObjectProperties and its C mirror, both ways: the decoder's accessors
// report them and the encoder's configuration and updates take them.
[[nodiscard]] inline iclforge_ac4_object_properties_t from_cpp(
    const iclforge::ac4::ObjectProperties& p) {
    iclforge_ac4_object_properties_t out{};
    out.active = p.active ? 1 : 0;
    out.gain_db = p.gain_db;
    out.priority = p.priority;
    out.x = p.position[0];
    out.y = p.position[1];
    out.z = p.position[2];
    out.zone_mask = p.zone_mask;
    out.enable_elevation = p.enable_elevation ? 1 : 0;
    out.snap = p.snap ? 1 : 0;
    out.width_x = p.width[0];
    out.width_y = p.width[1];
    out.width_z = p.width[2];
    out.screen_factor = p.screen_factor;
    out.depth_exponent = p.depth_exponent;
    out.has_distance = p.distance.has_value() ? 1 : 0;
    out.distance = p.distance.value_or(0.0);
    out.divergence = p.divergence;
    out.trim_disabled = p.trim_disabled ? 1 : 0;
    out.has_headphone_render_mode = p.headphone_render_mode.has_value() ? 1 : 0;
    out.headphone_render_mode = p.headphone_render_mode.value_or(0);
    out.head_track_disabled = p.head_track_disabled ? 1 : 0;
    return out;
}

[[nodiscard]] inline iclforge::ac4::ObjectProperties to_cpp(
    const iclforge_ac4_object_properties_t& p) {
    iclforge::ac4::ObjectProperties out;
    out.active = p.active != 0;
    out.gain_db = p.gain_db;
    out.priority = p.priority;
    out.position = {p.x, p.y, p.z};
    out.zone_mask = p.zone_mask;
    out.enable_elevation = p.enable_elevation != 0;
    out.snap = p.snap != 0;
    out.width = {p.width_x, p.width_y, p.width_z};
    out.screen_factor = p.screen_factor;
    out.depth_exponent = p.depth_exponent;
    out.distance = p.has_distance != 0 ? std::optional<double>(p.distance) : std::nullopt;
    out.divergence = p.divergence;
    out.trim_disabled = p.trim_disabled != 0;
    out.headphone_render_mode = p.has_headphone_render_mode != 0
                                    ? std::optional<int>(p.headphone_render_mode)
                                    : std::nullopt;
    out.head_track_disabled = p.head_track_disabled != 0;
    return out;
}

[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::ac4::DecodeError error) {
    switch (error) {
        case iclforge::ac4::DecodeError::kTruncated: return ICLFORGE_ERROR_AC4_DECODE_TRUNCATED;
        case iclforge::ac4::DecodeError::kInvalidToc: return ICLFORGE_ERROR_AC4_DECODE_INVALID_TOC;
        case iclforge::ac4::DecodeError::kInvalidStream:
            return ICLFORGE_ERROR_AC4_DECODE_INVALID_STREAM;
        case iclforge::ac4::DecodeError::kUnsupported: return ICLFORGE_ERROR_AC4_DECODE_UNSUPPORTED;
        case iclforge::ac4::DecodeError::kMissingIFrame:
            return ICLFORGE_ERROR_AC4_DECODE_MISSING_IFRAME;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::ac4::EncodeError error) {
    switch (error) {
        case iclforge::ac4::EncodeError::kInvalidConfig:
            return ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG;
        case iclforge::ac4::EncodeError::kInvalidInput:
            return ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

}  // namespace iclforge_c
