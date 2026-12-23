#include "CryptoAuth.h"

#include <mbedtls/md.h>
#include <string.h>

namespace CryptoAuth {

namespace {

String bytesToHexLower(const uint8_t* bytes, size_t len) {
    static const char kHex[] = "0123456789abcdef";
    String out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out += kHex[(bytes[i] >> 4) & 0x0F];
        out += kHex[bytes[i] & 0x0F];
    }
    return out;
}

String base64UrlNoPad(const uint8_t* data, size_t len) {
    static const char kTable[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    String out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t b0 = data[i];
        uint32_t b1 = (i + 1 < len) ? data[i + 1] : 0;
        uint32_t b2 = (i + 2 < len) ? data[i + 2] : 0;
        uint32_t triple = (b0 << 16) | (b1 << 8) | b2;

        out += kTable[(triple >> 18) & 0x3F];
        out += kTable[(triple >> 12) & 0x3F];
        if (i + 1 < len) {
            out += kTable[(triple >> 6) & 0x3F];
        }
        if (i + 2 < len) {
            out += kTable[triple & 0x3F];
        }
    }
    return out;
}

bool sha256TwoParts(const uint8_t* part1, size_t len1,
                    const uint8_t* part2, size_t len2,
                    uint8_t outDigest[32]) {
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (info == nullptr || mbedtls_md_setup(&ctx, info, 0) != 0) {
        mbedtls_md_free(&ctx);
        return false;
    }
    mbedtls_md_starts(&ctx);
    if (part1 != nullptr && len1 > 0) {
        mbedtls_md_update(&ctx, part1, len1);
    }
    if (part2 != nullptr && len2 > 0) {
        mbedtls_md_update(&ctx, part2, len2);
    }
    mbedtls_md_finish(&ctx, outDigest);
    mbedtls_md_free(&ctx);
    return true;
}

}  // namespace

String hmacSha256Hex(const String& secret, const String& data) {
    // RFC 2104 HMAC-SHA256 built directly on SHA-256 for ESP32 core 2.x/3.x/4.x portability.
    uint8_t keyBlock[64];
    memset(keyBlock, 0, sizeof(keyBlock));

    const uint8_t* keyPtr = reinterpret_cast<const uint8_t*>(secret.c_str());
    size_t keyLen = secret.length();
    if (keyLen > sizeof(keyBlock)) {
        sha256TwoParts(keyPtr, keyLen, nullptr, 0, keyBlock);
    } else if (keyLen > 0) {
        memcpy(keyBlock, keyPtr, keyLen);
    }

    uint8_t ipad[64];
    uint8_t opad[64];
    for (size_t i = 0; i < 64; ++i) {
        ipad[i] = keyBlock[i] ^ 0x36;
        opad[i] = keyBlock[i] ^ 0x5C;
    }

    uint8_t innerDigest[32] = {0};
    sha256TwoParts(ipad, sizeof(ipad),
                   reinterpret_cast<const uint8_t*>(data.c_str()), data.length(),
                   innerDigest);

    uint8_t outerDigest[32] = {0};
    sha256TwoParts(opad, sizeof(opad), innerDigest, sizeof(innerDigest), outerDigest);
    return bytesToHexLower(outerDigest, sizeof(outerDigest));
}

String sha256Hex(const String& data) {
    uint8_t digest[32] = {0};
    sha256TwoParts(reinterpret_cast<const uint8_t*>(data.c_str()), data.length(), nullptr, 0, digest);
    return bytesToHexLower(digest, sizeof(digest));
}

String sha256Base64UrlUid(const String& uid) {
    String normalized = uid;
    normalized.trim();
    normalized.toUpperCase();
    uint8_t digest[32] = {0};
    sha256TwoParts(reinterpret_cast<const uint8_t*>(normalized.c_str()),
                   normalized.length(), nullptr, 0, digest);
    return base64UrlNoPad(digest, sizeof(digest));
}

bool safeEquals(const String& a, const String& b) {
    if (a.length() != b.length()) {
        return false;
    }
    uint8_t diff = 0;
    for (size_t i = 0; i < a.length(); ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0;
}

NonceCache::NonceCache() : nextIdx_(0), count_(0) {}

bool NonceCache::contains(const String& nonce) const {
    for (size_t i = 0; i < count_; ++i) {
        if (items_[i] == nonce) {
            return true;
        }
    }
    return false;
}

void NonceCache::remember(const String& nonce) {
    if (contains(nonce)) {
        return;
    }
    items_[nextIdx_] = nonce;
    nextIdx_ = (nextIdx_ + 1) % kCapacity;
    if (count_ < kCapacity) {
        count_++;
    }
}

}  // namespace CryptoAuth
