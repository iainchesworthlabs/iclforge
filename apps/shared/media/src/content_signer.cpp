#include "content_signer.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

#include <fmt/format.h>

#include "iclforge/base/crypto/x509.hpp"
#include "iclforge/base/version.hpp"

namespace iclforge::inline v1::apps {

namespace crypto = iclforge::base::crypto;

std::int64_t now_epoch() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::expected<SigningMaterial, SigningProblem> load_signing_material(const ContentSigner& signer) {
    const auto failed = [](const crypto::CredentialError& error, SigningProblem::Kind absent) {
        return std::unexpected(SigningProblem{
            .kind = error.kind == crypto::CredentialErrorKind::kAbsent ? absent
                                                                       : SigningProblem::Kind::kBad,
            .message = error.message});
    };
    auto key = crypto::load_content_key(signer.key_path);
    if (!key.has_value()) {
        return failed(key.error(), SigningProblem::Kind::kNoKey);
    }
    auto certificates = crypto::load_content_chain(signer.chain_paths);
    if (!certificates.has_value()) {
        return failed(certificates.error(), SigningProblem::Kind::kNoChain);
    }
    auto credentials = crypto::make_credentials(std::move(*key), std::move(*certificates));
    if (!credentials.has_value()) {
        return failed(credentials.error(), SigningProblem::Kind::kBad);
    }
    SigningMaterial material;
    material.credentials = std::move(*credentials);
    material.options.signed_date =
        signer.signed_date.value_or(crypto::format_iso8601_utc(now_epoch()));
    // The chain must be valid on the day it signs, and the leaf must be allowed to.
    material.options.chain_policy.valid_at =
        crypto::parse_iso8601_utc(material.options.signed_date);
    material.options.chain_policy.required_leaf_title = signer.leaf_title;
    // The signer information of CS spec v2.6 section 5.3.
    material.options.metadata = signer.metadata;
    material.options.metadata.application_version = std::string(iclforge::base::version_string);
    material.options.metadata.build_hash = std::string(iclforge::base::git_commit);
    return material;
}

std::string signing_refusal(const SigningMaterial& material) {
    const std::array<std::byte, 32> digest{};
    const auto trial = crypto::sign_content_digest(digest, material.credentials, material.options);
    return trial.has_value() ? std::string{}
                             : fmt::format("{}: {}", crypto::to_string(trial.error().code),
                                           trial.error().message);
}

}  // namespace iclforge::apps
