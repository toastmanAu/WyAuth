/**
 * WyAuthTypes.h — Core types and interfaces for WyAuth
 *
 * WyAuth is a modular, platform-agnostic embedded authentication library.
 * It provides a unified API for authenticating users via blockchain-based
 * identity systems (JoyID/CKB, WalletConnect, etc.) on embedded devices.
 *
 * Architecture:
 *
 *   WyAuth
 *   ├── Core          — session management, base interfaces
 *   ├── Providers     — chain-specific auth (JoyID/CKB, ETH, BTC, ...)
 *   ├── Transports    — how credential gets from phone to device
 *   │   ├── Worker    — Cloudflare Worker (centralized, easiest)
 *   │   ├── CKBCell   — on-chain cell relay (trustless)
 *   │   ├── Nostr     — Nostr relay (decentralized)
 *   │   └── Direct    — local WiFi/BLE (no internet needed)
 *   └── Backends      — verification crypto (P-256, secp256k1, ed25519)
 *
 * Usage:
 *   #include "WyAuth.h"
 *   WyAuth<JoyIDProvider, WorkerTransport> auth(providerConfig, transportConfig);
 *   String qrURL = auth.beginSession("WyVault");
 *   WyAuthCredential cred;
 *   if (auth.poll(cred)) {
 *     if (auth.verify(cred)) { ... }
 *   }
 */

#pragma once
#include <Arduino.h>
#include <functional>

// ── Version ───────────────────────────────────────────────────────────────────

#define WYAUTH_VERSION_MAJOR 1
#define WYAUTH_VERSION_MINOR 0
#define WYAUTH_VERSION_PATCH 0
#define WYAUTH_VERSION "1.0.0"

// ── Result type ───────────────────────────────────────────────────────────────

enum class WyAuthStatus {
  OK = 0,
  PENDING,          // Not yet received
  TIMEOUT,          // Poll timed out
  VERIFY_FAILED,    // Signature invalid
  TRANSPORT_ERROR,  // Network/relay error
  PARSE_ERROR,      // Malformed credential
  NOT_INITIALIZED,  // beginSession() not called
};

// ── Credential ────────────────────────────────────────────────────────────────
// Chain-agnostic. Providers populate what's relevant.

struct WyAuthCredential {
  // Identity
  String  chain;        // "ckb", "eth", "btc", "sol", ...
  String  address;      // Native chain address
  String  pubkeyHex;    // Hex-encoded public key (compressed or uncompressed)
  String  keyType;      // Provider-specific ("main", "sub", "hardware", ...)

  // Proof
  String  signature;    // Hex-encoded signature (DER or raw, provider-specific)
  String  challenge;    // What was signed
  String  algorithm;    // "secp256r1", "secp256k1", "ed25519", ...

  // Metadata
  String  provider;     // "joyid", "walletconnect", "metamask", ...
  String  transport;    // "worker", "ckbcell", "nostr", "direct"
  uint32_t timestamp;   // Unix timestamp of auth

  bool    valid = false;
};

// ── Callbacks ─────────────────────────────────────────────────────────────────

using WyAuthPollCallback = std::function<void(uint32_t elapsedMs, uint8_t pct)>;
using WyAuthEventCallback = std::function<void(WyAuthStatus, const WyAuthCredential&)>;

// ── Provider interface ────────────────────────────────────────────────────────
// Implement this to add a new chain / wallet type

class IWyAuthProvider {
public:
  virtual ~IWyAuthProvider() = default;

  /** Chain identifier, e.g. "ckb", "eth" */
  virtual const char* chain() const = 0;

  /** Provider identifier, e.g. "joyid", "walletconnect" */
  virtual const char* name() const = 0;

  /** Signature algorithm: "secp256r1", "secp256k1", "ed25519" */
  virtual const char* algorithm() const = 0;

  /**
   * Build the authentication URL to display as a QR code.
   * @param sessionId   Unique session token
   * @param callbackURL Where the wallet should redirect after auth
   * @param appName     App name shown in wallet UI
   * @param logoURL     Optional logo URL shown in wallet UI
   */
  virtual String buildAuthURL(
    const String& sessionId,
    const String& callbackURL,
    const char* appName,
    const char* logoURL = ""
  ) const = 0;

  /**
   * Parse the raw JSON credential received from the transport.
   * @returns true if parsed successfully
   */
  virtual bool parseCredential(const String& json, WyAuthCredential& out) const = 0;

  /**
   * Verify the credential's signature cryptographically.
   * @returns true if signature is valid for the claimed pubkey
   */
  virtual bool verify(const WyAuthCredential& cred) const = 0;
};

// ── Transport interface ───────────────────────────────────────────────────────
// Implement this to add a new relay mechanism

class IWyAuthTransport {
public:
  virtual ~IWyAuthTransport() = default;

  /** Transport identifier: "worker", "ckbcell", "nostr", "direct" */
  virtual const char* name() const = 0;

  /**
   * Generate the callback URL that the wallet will redirect to.
   * This URL receives the signed credential.
   */
  virtual String callbackURL(const String& sessionId) const = 0;

  /**
   * Poll for the credential. Called repeatedly until credential
   * arrives or timeout.
   *
   * @param sessionId   Session to poll for
   * @param out         Populated on success
   * @returns PENDING (keep polling), OK (got it), or error status
   */
  virtual WyAuthStatus poll(const String& sessionId, String& rawJson) = 0;

  /** Called when session is complete — transport can clean up */
  virtual void cleanup(const String& sessionId) {}
};
