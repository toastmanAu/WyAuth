/**
 * WalletConnectProvider.h — WyAuth provider for WalletConnect v2
 *
 * Supports ETH, Polygon, and any EVM chain via WalletConnect.
 * Uses secp256k1 (same curve as Ethereum) for signature verification.
 *
 * Status: PLANNED — v1.2
 *
 * Architecture:
 *   WalletConnect uses a relay server (wc.relay.walletconnect.com) by default.
 *   For embedded devices, we use the WC URI scheme to build the QR code,
 *   then poll via the WC relay API (WebSocket) or via our Worker proxy.
 *
 * The WC URI format:
 *   wc:<topic>@2?relay-protocol=irn&symKey=<hex>
 *
 * Signature verification: ECDSA on secp256k1, keccak256 hash.
 * On ESP32: use mbedTLS + custom secp256k1 params (not natively in mbedTLS,
 * but can be added via mbedtls_ecp_curve_info).
 *
 * Alternative: use the tiny-secp256k1 or bitcoin-core/secp256k1 compiled
 * to RISC-V or xtensa via emscripten (heavy but possible).
 *
 * Simpler path: verify on-chain via eth_call to ecrecover precompile.
 */

#pragma once
#include "../core/WyAuthTypes.h"

class WalletConnectProvider : public IWyAuthProvider {
public:
  struct Config {
    const char* projectId   = "";      // WalletConnect project ID
    const char* chainId     = "eip155:1"; // Default: Ethereum mainnet
    const char* relayURL    = "wss://relay.walletconnect.com";
  };

  explicit WalletConnectProvider(const Config& cfg = {}) : _cfg(cfg) {}

  const char* chain()     const override { return "eth"; }
  const char* name()      const override { return "walletconnect"; }
  const char* algorithm() const override { return "secp256k1"; }

  String buildAuthURL(
    const String& sessionId,
    const String& callbackURL,
    const char* appName,
    const char* logoURL = ""
  ) const override {
    // TODO: generate WC pairing URI
    // wc:<topic>@2?relay-protocol=irn&symKey=<key>
    // This requires generating a topic + sym key, then listening on WC relay
    return ""; // placeholder
  }

  bool parseCredential(const String& json, WyAuthCredential& out) const override {
    // TODO: parse WC session approval + signed auth message
    return false; // placeholder
  }

  bool verify(const WyAuthCredential& cred) const override {
    // TODO: ecrecover(keccak256(message), signature) == address
    // Can use mbedTLS secp256k1 custom params
    // Or verify via eth_call ecrecover on local/light node
    return false; // placeholder
  }

private:
  Config _cfg;
};

// NOTE: For cross-chain ambitions, the verify() pattern stays identical
// regardless of chain — just swap the curve (secp256r1 → secp256k1 → ed25519)
// and the hash function (sha256 → keccak256 → sha512_256).
// WyAuth's template composition means you mix/match freely.
