/**
 * JoyIDProvider.h — WyAuth provider for JoyID (CKB passkey wallet)
 *
 * JoyID uses secp256r1 (P-256) signatures via WebAuthn passkeys.
 * Verification is done locally via mbedTLS (bundled with ESP-IDF).
 *
 * Reference:
 *   https://github.com/toastmanAu/joyid-sdk-js/tree/feat/embedded-polling-auth
 *   https://docs.joyid.dev/guide/ckb/connect
 */

#pragma once
#include "../core/WyAuthTypes.h"
#include <ArduinoJson.h>
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"

class JoyIDProvider : public IWyAuthProvider {
public:
  struct Config {
    /** JoyID app URL. Default: mainnet */
    const char* joyidAppURL = "https://app.joyid.dev";
    /** Network: "nervos" (CKB mainnet) or "nervos_testnet" */
    const char* network = "nervos";
  };

  explicit JoyIDProvider(const Config& cfg = {}) : _cfg(cfg) {}

  const char* chain()     const override { return "ckb"; }
  const char* name()      const override { return "joyid"; }
  const char* algorithm() const override { return "secp256r1"; }

  String buildAuthURL(
    const String& sessionId,
    const String& callbackURL,
    const char* appName,
    const char* logoURL = ""
  ) const override {
    // Build _data_ payload (mirrors buildJoyIDURL in the TS SDK)
    String payload = "{\"redirectURL\":\"" + callbackURL + "\""
                   + ",\"title\":\"" + String(appName) + "\""
                   + ",\"requestNetwork\":\"" + _cfg.network + "\"";
    if (strlen(logoURL)) payload += ",\"logo\":\"" + String(logoURL) + "\"";
    payload += "}";

    return String(_cfg.joyidAppURL)
         + "/auth?type=redirect&_data_=" + _base64urlEncode(payload);
  }

  bool parseCredential(const String& json, WyAuthCredential& out) const override {
    JsonDocument doc;
    if (deserializeJson(doc, json) != DeserializationError::Ok) return false;

    out.chain     = "ckb";
    out.provider  = "joyid";
    out.algorithm = "secp256r1";
    out.address   = doc["address"]   | "";
    out.pubkeyHex = doc["pubkey"]    | "";
    out.keyType   = doc["keyType"]   | "";
    out.signature = doc["signature"] | "";
    out.challenge = doc["challenge"] | "";
    out.timestamp = doc["timestamp"] | (uint32_t)0;
    out.valid     = out.address.length() > 0 && out.pubkeyHex.length() >= 130;
    return out.valid;
  }

  bool verify(const WyAuthCredential& cred) const override {
    if (cred.pubkeyHex.length() < 130) return false;

    uint8_t pubkey[65], sig[72], hash[32];
    _hexToBytes(cred.pubkeyHex.c_str(), pubkey, 65);
    _hexToBytes(cred.signature.c_str(), sig, sizeof(sig));

    // SHA-256 the challenge
    mbedtls_sha256(
      (const uint8_t*)cred.challenge.c_str(),
      cred.challenge.length(), hash, 0
    );

    // P-256 ECDSA verify via mbedTLS
    mbedtls_ecdsa_context ctx;
    mbedtls_ecdsa_init(&ctx);
    mbedtls_ecp_group_load(&ctx.grp, MBEDTLS_ECP_DP_SECP256R1);

    if (mbedtls_ecp_point_read_binary(&ctx.grp, &ctx.Q, pubkey, 65) != 0) {
      mbedtls_ecdsa_free(&ctx); return false;
    }

    // Parse DER (r,s)
    mbedtls_mpi r, s;
    mbedtls_mpi_init(&r); mbedtls_mpi_init(&s);
    uint8_t rlen = sig[3];
    mbedtls_mpi_read_binary(&r, sig + 4, rlen);
    uint8_t slen = sig[4 + rlen + 1];
    mbedtls_mpi_read_binary(&s, sig + 4 + rlen + 2, slen);

    int ret = mbedtls_ecdsa_verify(&ctx.grp, hash, 32, &ctx.Q, &r, &s);
    mbedtls_mpi_free(&r); mbedtls_mpi_free(&s);
    mbedtls_ecdsa_free(&ctx);
    return ret == 0;
  }

private:
  Config _cfg;

  String _base64urlEncode(const String& in) const {
    static const char* b64 =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    String out;
    const uint8_t* s = (const uint8_t*)in.c_str();
    size_t len = in.length();
    for (size_t i = 0; i < len; i += 3) {
      uint32_t b = s[i] << 16;
      if (i+1 < len) b |= s[i+1] << 8;
      if (i+2 < len) b |= s[i+2];
      out += b64[(b>>18)&63]; out += b64[(b>>12)&63];
      if (i+1 < len) out += b64[(b>>6)&63];
      if (i+2 < len) out += b64[b&63];
    }
    return out;
  }

  static size_t _hexToBytes(const char* hex, uint8_t* out, size_t maxLen) {
    size_t len = strlen(hex) / 2; if (len > maxLen) len = maxLen;
    for (size_t i = 0; i < len; i++) {
      auto n = [](char c) -> uint8_t {
        return c>='a'?c-'a'+10 : c>='A'?c-'A'+10 : c-'0';
      };
      out[i] = (n(hex[i*2]) << 4) | n(hex[i*2+1]);
    }
    return len;
  }
};
