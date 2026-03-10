/**
 * WorkerTransport.h — WyAuth transport via Cloudflare Worker
 *
 * The Worker acts as a relay:
 *   1. Wallet redirects to Worker /callback with signed credential
 *   2. Worker stores in KV (10 min TTL)
 *   3. Device polls Worker /session/<id>
 *
 * Worker source: ../../worker/wyauth-worker.ts
 * Deploy: cd worker && wrangler deploy
 */

#pragma once
#include "../core/WyAuthTypes.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

class WorkerTransport : public IWyAuthTransport {
public:
  struct Config {
    const char* workerURL = "https://wyauth.wyltekindustries.workers.dev";
    bool        insecure  = false;  // set true to skip cert verify (dev only)
  };

  explicit WorkerTransport(const Config& cfg = {}) : _cfg(cfg) {}

  const char* name() const override { return "worker"; }

  String callbackURL(const String& sessionId) const override {
    return String(_cfg.workerURL) + "/callback?session=" + sessionId;
  }

  WyAuthStatus poll(const String& sessionId, String& rawJson) override {
    String url = String(_cfg.workerURL) + "/session/" + sessionId;

    HTTPClient http;
    WiFiClientSecure client;
    if (_cfg.insecure) client.setInsecure();

    http.begin(client, url);
    int code = http.GET();

    if (code == 200) {
      rawJson = http.getString();
      http.end();
      return WyAuthStatus::OK;
    }

    http.end();
    if (code == 404) return WyAuthStatus::PENDING;
    return WyAuthStatus::TRANSPORT_ERROR;
  }

  void cleanup(const String&) override {
    // Worker auto-deletes after retrieval (single-use KV key)
  }

private:
  Config _cfg;
};
