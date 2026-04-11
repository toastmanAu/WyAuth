/**
 * CKBPaymentProvider.h — WyAuth payment QR for CKB (nervos: URI scheme)
 *
 * Generates CKB payment invoice QR codes using the nervos: URI scheme,
 * as implemented in JoyID by App5 Labs (added at Phill's request, 2026).
 *
 * Modelled on BIP-21 (Bitcoin payment URIs):
 *   bitcoin:<address>?amount=<value>
 *
 * CKB equivalent:
 *   nervos:<ckb_address>?amount=<ckb_amount>
 *
 * Scanning this URI in JoyID opens a pre-filled send transaction:
 *   - Recipient address already set
 *   - Amount pre-populated
 *   - User just hits confirm + biometric = done
 *
 * This is NOT an auth provider — it's a payment flow.
 * Use this alongside WyAuth<JoyIDProvider, ...> for auth:
 *   - Payment QR: prove payment / trigger unlock by paying
 *   - Auth QR:    prove identity / ownership
 *
 * Real-world use (Blackbox POS terminal):
 *   1. Merchant enters amount
 *   2. Display shows nervos: QR
 *   3. Customer scans in JoyID → confirm → paid
 *   4. Terminal polls CKB node for incoming tx to merchant address
 *
 * No callback needed — payment flows directly on-chain.
 * Poll CKBPaymentMonitor for confirmation.
 */

#pragma once
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "ckb_address.h"  /* shared bech32 parser from ckb-light-esp/ckb_core */

// ── Payment invoice ───────────────────────────────────────────────────────────

struct CKBInvoice {
  String address;       // ckb1q... merchant address
  uint64_t amountCKB;   // Amount in CKB (whole units)
  uint64_t amountShannons; // 1 CKB = 100,000,000 shannons
  String label;         // Optional: merchant/item name (shown in JoyID UI)
  String message;       // Optional: invoice message
  String uri;           // Generated nervos: URI
  String qrData;        // Same as uri — what to encode in QR
};

// ── CKBPaymentProvider ────────────────────────────────────────────────────────

class CKBPaymentProvider {
public:
  struct Config {
    /** Merchant CKB address */
    const char* address = "";
    /** CKB node RPC for polling confirmations */
    const char* ckbRPCURL = "https://mainnet.ckb.dev";
    /** Shannons per CKB */
    static constexpr uint64_t SHANNONS_PER_CKB = 100000000ULL;
  };

  explicit CKBPaymentProvider(const Config& cfg) : _cfg(cfg) {}

  /**
   * Build a nervos: payment URI for the given amount.
   *
   * @param amountCKB   Amount in CKB (e.g. 10.5 → pass as 10, use amountShannons for precision)
   * @param label       Optional label shown in JoyID (merchant name, item)
   * @param message     Optional message
   */
  CKBInvoice buildInvoice(
    float amountCKB,
    const char* label   = "",
    const char* message = ""
  ) const {
    CKBInvoice inv;
    inv.address         = _cfg.address;
    inv.amountCKB       = (uint64_t)amountCKB;
    inv.amountShannons  = (uint64_t)(amountCKB * Config::SHANNONS_PER_CKB);

    // Build nervos: URI (BIP-21 style)
    // nervos:<address>?amount=<ckb>
    inv.uri = "nervos:" + inv.address + "?amount=" + String(amountCKB, 8);
    if (strlen(label))   inv.uri += "&label="   + _urlEncode(label);
    if (strlen(message)) inv.uri += "&message=" + _urlEncode(message);

    inv.qrData = inv.uri;
    return inv;
  }

  /**
   * Poll CKB node for incoming payment to merchant address.
   * Returns true when a tx of >= expectedShannons is confirmed.
   *
   * @param expectedShannons  Minimum payment amount
   * @param timeoutMs         How long to wait
   * @param confirmations     Required block confirmations (default 1)
   */
  bool pollForPayment(
    uint64_t expectedShannons,
    uint32_t timeoutMs     = 300000,
    uint8_t  confirmations = 1,
    uint32_t intervalMs    = 5000
  ) {
    uint32_t start     = millis();
    uint64_t fromBlock = _getTipBlockNumber();

    while (millis() - start < timeoutMs) {
      delay(intervalMs);
      uint64_t toBlock = _getTipBlockNumber();
      if (toBlock >= fromBlock + confirmations) {
        if (_checkIncomingCells(expectedShannons, fromBlock, toBlock))
          return true;
        fromBlock = toBlock;  // slide window — don't re-scan old blocks
      }
    }
    return false;
  }

private:
  Config _cfg;

  /**
   * Query the CKB indexer for cells received at the merchant address
   * between fromBlock and toBlock with capacity >= expectedShannons.
   *
   * Uses the CKB indexer get_cells RPC (available on mainnet.ckb.dev and
   * any node running ckb-indexer). Parses the CKB full address format
   * (RFC-0021 bech32m) to extract the lock script inline — no external
   * address-parsing library needed on embedded.
   */
  bool _checkIncomingCells(uint64_t expectedShannons,
                            uint64_t fromBlock,
                            uint64_t toBlock) const {
    ckb_lock_script_t ls = {0};
    if (!ckb_address_parse(_cfg.address, &ls)) return false;

    char lock_json[256] = {0};
    if (ckb_lock_script_to_json(&ls, lock_json, sizeof(lock_json)) < 0) return false;

    // get_cells with block_range filter — returns cells created in [from, to]
    String body =
      "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"get_cells\",\"params\":[{"
      "\"script\":" + lock_json + ","
      "\"script_type\":\"lock\","
      "\"filter\":{\"block_range\":[\"0x" + String(fromBlock, 16) +
                                  "\",\"0x" + String(toBlock,  16) + "\"]}"
      "},\"asc\",\"0x10\"]}";   // 0x10 = 16 results max

    HTTPClient http;
    WiFiClientSecure wc;
    wc.setInsecure();
    http.begin(wc, _cfg.ckbRPCURL);
    http.addHeader("Content-Type", "application/json");
    int code = http.POST(body);
    String resp = http.getString();
    http.end();

    if (code != 200) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) return false;

    JsonArray objects = doc["result"]["objects"].as<JsonArray>();
    for (JsonObject cell : objects) {
      String cap_hex = cell["output"]["capacity"] | "0x0";
      uint64_t cap = strtoull(cap_hex.c_str() + 2, nullptr, 16);
      if (cap >= expectedShannons) return true;
    }
    return false;
  }

  uint64_t _getTipBlockNumber() const {
    HTTPClient http;
    WiFiClientSecure client;
    client.setInsecure();
    http.begin(client, _cfg.ckbRPCURL);
    http.addHeader("Content-Type", "application/json");
    http.POST("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"get_tip_block_number\",\"params\":[]}");
    JsonDocument doc;
    deserializeJson(doc, http.getString());
    http.end();
    String hex = doc["result"] | "0x0";
    return strtoull(hex.c_str() + 2, nullptr, 16);
  }

  static String _urlEncode(const char* str) {
    String out;
    for (const char* p = str; *p; p++) {
      if (isalnum(*p) || *p=='-' || *p=='_' || *p=='.' || *p=='~') {
        out += *p;
      } else {
        char buf[4];
        snprintf(buf, sizeof(buf), "%%%02X", (uint8_t)*p);
        out += buf;
      }
    }
    return out;
  }
};
