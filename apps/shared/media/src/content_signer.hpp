#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "iclforge/base/crypto/content_signature.hpp"
#include "iclforge/base/crypto/credentials.hpp"

// The operator's own key, certificates and signer information for an AC-4 content signature
// (docs/concepts/object-signing.md), loaded the same way for forge's `ac4-sign` and `sign-content`
// and for the Forge GUI's AC-4 page. No key or certificate is stored or shipped.

namespace iclforge::inline v1::apps {

struct ContentSigner {
    // Empty: ICLFORGE_CONTENT_KEY_FILE or ICLFORGE_CONTENT_KEY, and ICLFORGE_CONTENT_CHAIN_FILE.
    std::string key_path;
    std::vector<std::string> chain_paths;
    // The time of signing, "YYYY-MM-DDTHH:MM:SS" UTC; unset takes the clock's.
    std::optional<std::string> signed_date;
    // The title the signing certificate must carry; empty checks none.
    std::string leaf_title{iclforge::base::crypto::kDefaultLeafTitle};
    // application_version and build_hash are filled in with this build's.
    iclforge::base::crypto::SignerMetadata metadata;
};

struct SigningMaterial {
    iclforge::base::crypto::SigningCredentials credentials;
    iclforge::base::crypto::SignOptions options;
};

struct SigningProblem {
    enum class Kind : std::uint8_t {
        kNoKey,    // no key was named
        kNoChain,  // no certificates were named
        kBad,      // one that was named is unusable; `message` says why
    };
    Kind kind = Kind::kBad;
    std::string message;
};

[[nodiscard]] std::int64_t now_epoch();

[[nodiscard]] std::expected<SigningMaterial, SigningProblem> load_signing_material(
    const ContentSigner& signer);

// Signs a throwaway digest, so that a key that is not its chain's, or a date outside the
// certificates' validity, is found before an encode and not after it. Why not, or empty.
[[nodiscard]] std::string signing_refusal(const SigningMaterial& material);

}  // namespace iclforge::apps
