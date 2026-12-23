#ifndef CRYPTO_AUTH_H
#define CRYPTO_AUTH_H

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

namespace CryptoAuth {

// Computes HMAC-SHA256 and returns a 64-char lowercase hex string (MF-24, MF-27).
String hmacSha256Hex(const String& secret, const String& data);

// Computes SHA-256 and returns a 64-char lowercase hex string (BR-8 tokenHash).
String sha256Hex(const String& data);

// Computes Base64URL(SHA-256(uid.trim().toUpperCase())) matching server Util.uidHash (MF-33).
String sha256Base64UrlUid(const String& uid);

// Constant-time string comparison to prevent timing leaks.
bool safeEquals(const String& a, const String& b);

// Circular replay-protection cache for used command nonces (BR-7).
class NonceCache {
public:
    static const size_t kCapacity = 32;

    NonceCache();
    bool contains(const String& nonce) const;
    void remember(const String& nonce);

private:
    String items_[kCapacity];
    size_t nextIdx_;
    size_t count_;
};

}  // namespace CryptoAuth

#endif  // CRYPTO_AUTH_H
