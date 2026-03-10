/**
 * CKBCellTransport.h — WyAuth transport via CKB on-chain cell (trustless)
 *
 * Fully decentralized — no trusted relay. The credential is stored in a
 * CKB cell, discoverable only by the device that knows the session ID.
 *
 * Flow:
 *   1. Device generates sessionId, builds QR
 *   2. Wallet redirects to static callback page (Cloudflare Pages / IPFS)
 *   3. Page writes credential into CKB cell:
 *      - lock args = keccak256(sessionId)  ← only device can find this
 *      - output data = JSON credential
 *      - capacity = 200 CKB (refunded on retrieval)
 *   4. Device polls CKB Indexer for cell with matching lock args
 *   5. Device consumes cell, reclaims CKB (net cost: ~0.001 CKB in fees)
 *
 * Why this is uniquely possible on CKB:
 *   - Arbitrary lock script = only session holder can discover/consume
 *   - Arbitrary cell data = credential stored directly on-chain
 *   - Cell lifecycle = created for auth, destroyed after use
 *   - CKB light client in firmware = zero external dependencies possible
 *
 * Status: PLANNED — v1.1
 * Reference: docs/ckb-backend.md
 */

#pragma once
#include "../core/WyAuthTypes.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

class CKBCellTransport : public IWyAuthTransport {
public:
  struct Config {
    /** CKB Indexer RPC URL */
    const char* indexerURL   = "https://mainnet.ckb.dev/indexer";
    /** CKB RPC for submitting consume tx */
    const char* ckbRPCURL    = "https://mainnet.ckb.dev";
    /** Static callback page URL — receives wallet redirect, writes CKB cell */
    const char* callbackBase = "https://auth.wyltekindustries.com";
    /** Lock code hash for session-keyed cells */
    const char* lockCodeHash = "0x..."; // TODO: deploy custom lock script
  };

  explicit CKBCellTransport(const Config& cfg = {}) : _cfg(cfg) {}

  const char* name() const override { return "ckbcell"; }

  String callbackURL(const String& sessionId) const override {
    // Static page that receives JoyID redirect and writes the CKB cell
    return String(_cfg.callbackBase) + "?session=" + sessionId;
  }

  WyAuthStatus poll(const String& sessionId, String& rawJson) override {
    // Derive lock args from session ID (keccak256 of session bytes)
    String lockArgs = _keccak256Hex(sessionId);

    // Query indexer for cell with matching lock script
    String reqBody = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"get_cells\","
      "\"params\":[{\"script\":{\"code_hash\":\"" + String(_cfg.lockCodeHash) + "\","
      "\"hash_type\":\"type\",\"args\":\"0x" + lockArgs + "\"},"
      "\"script_type\":\"lock\"},\"asc\",\"0x10\"]}";

    HTTPClient http;
    WiFiClientSecure client;
    client.setInsecure(); // TODO: pin cert

    http.begin(client, String(_cfg.indexerURL));
    http.addHeader("Content-Type", "application/json");
    int code = http.POST(reqBody);

    if (code != 200) { http.end(); return WyAuthStatus::TRANSPORT_ERROR; }

    JsonDocument doc;
    if (deserializeJson(doc, http.getString()) != DeserializationError::Ok) {
      http.end(); return WyAuthStatus::TRANSPORT_ERROR;
    }
    http.end();

    auto objects = doc["result"]["objects"];
    if (objects.size() == 0) return WyAuthStatus::PENDING;

    // Cell found — extract data field
    String hexData = objects[0]["output_data"] | "";
    if (hexData.length() < 4) return WyAuthStatus::PENDING;

    rawJson = _hexToString(hexData);
    _pendingCellOutpoint = objects[0]["out_point"]["tx_hash"].as<String>()
                         + ":" + objects[0]["out_point"]["index"].as<String>();
    return WyAuthStatus::OK;
  }

  void cleanup(const String& sessionId) override {
    // TODO: submit tx consuming the cell to reclaim CKB
    // For now: cell expires via TTL lock script after 24h
    (void)sessionId;
  }

private:
  Config _cfg;
  String _pendingCellOutpoint;

  // Minimal keccak256 stub — replace with real impl (tiny-keccak or similar)
  static String _keccak256Hex(const String& input) {
    // PLACEHOLDER — use a real keccak256 for production
    // Options: ethereum/aleth keccak, or call via Worker (defeats purpose),
    // or use the CKB SDK's blake2b as alternative lock args derivation
    return input; // NOT SECURE — replace before production use
  }

  static String _hexToString(const String& hex) {
    String out;
    const char* h = hex.c_str();
    if (h[0]=='0' && h[1]=='x') h += 2;
    size_t len = strlen(h) / 2;
    for (size_t i = 0; i < len; i++) {
      auto n = [](char c) -> uint8_t {
        return c>='a'?c-'a'+10 : c>='A'?c-'A'+10 : c-'0';
      };
      out += (char)((n(h[i*2]) << 4) | n(h[i*2+1]));
    }
    return out;
  }
};
