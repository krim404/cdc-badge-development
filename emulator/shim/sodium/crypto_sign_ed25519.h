/**
 * \file sodium/crypto_sign_ed25519.h (host shim) - the two libsodium calls of
 * the firmware's Crypto.cpp, on Monocypher. Both store an Ed25519 secret key
 * as seed and public key (RFC 8032).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "monocypher-ed25519.h"

#define crypto_sign_ed25519_SEEDBYTES      32U
#define crypto_sign_ed25519_SECRETKEYBYTES 64U
#define crypto_sign_ed25519_BYTES          64U

static inline int crypto_sign_ed25519_seed_keypair(uint8_t* pub, uint8_t* secret, const uint8_t* seed)
{
    uint8_t copy[crypto_sign_ed25519_SEEDBYTES]; /* wiped by the call */
    memcpy(copy, seed, sizeof(copy));
    crypto_ed25519_key_pair(secret, pub, copy);
    return 0;
}

static inline int crypto_sign_ed25519_detached(uint8_t* sig, unsigned long long* sigLen,
                                               const uint8_t* msg, unsigned long long len,
                                               const uint8_t* secret)
{
    crypto_ed25519_sign(sig, secret, msg, (size_t)len);
    if (sigLen) {
        *sigLen = crypto_sign_ed25519_BYTES;
    }
    return 0;
}
