#include "ApiClient.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <time.h>

#include "CryptoAuth.h"

namespace {
const int64_t kMinValidEpoch = 1700000000LL;
const uint32_t kWifiRetryMs = 5000UL;
const uint32_t kNtpResyncMs = 3600000UL;  // 1 hour (MF-28)
const uint32_t kMinBackoffMs = 2000UL;
const uint32_t kMaxBackoffMs = 30000UL;
const uint16_t kHttpTimeoutMs = 15000;
const uint16_t kConnectTimeoutMs = 15000;

int64_t parseHttpDateUtc(const String& dateHdr) {
    int day = 0, year = 0, hour = 0, minute = 0, sec = 0;
    char monStr[4] = {0};
    if (sscanf(dateHdr.c_str(), "%*3s, %d %3s %d %d:%d:%d",
               &day, monStr, &year, &hour, &minute, &sec) != 6) {
        return 0;
    }
    static const char* kMonths[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    int month = 0;
    for (int i = 0; i < 12; ++i) {
        if (strcmp(monStr, kMonths[i]) == 0) {
            month = i + 1;
            break;
        }
    }
    if (month == 0 || year < 2023) {
        return 0;
    }
    int64_t y = year - (month <= 2 ? 1 : 0);
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = era * 146097 + doe - 719468;
    return days * 86400LL + hour * 3600LL + minute * 60LL + sec;
}
}  // namespace

ApiClient::ApiClient()
    : serverOnline_(false),
      ntpRequested_(false),
      lastWifiAttemptMs_(0),
      lastNtpSyncMs_(0),
      nextAllowedRequestMs_(0),
      backoffMs_(kMinBackoffMs),
      serverEpochOffset_(0) {}

void ApiClient::begin(const DeviceConfigData& cfg) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
    lastWifiAttemptMs_ = millis();
}

void ApiClient::ensureWiFi(const DeviceConfigData& cfg, uint32_t nowMs) {
    if (WiFi.status() == WL_CONNECTED) {
        if (!ntpRequested_) {
            syncTimeIfNeeded(nowMs, true);
        }
        return;
    }
    serverOnline_ = false;
    if ((nowMs - lastWifiAttemptMs_) >= kWifiRetryMs) {
        lastWifiAttemptMs_ = nowMs;
        Serial.println("[NET] Reconnecting to Wi-Fi: " + cfg.wifiSsid);
        WiFi.disconnect();
        WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
    }
}

void ApiClient::syncTimeIfNeeded(uint32_t nowMs, bool force) {
    if (!isWiFiConnected()) {
        return;
    }
    if (!force && ntpRequested_ && (nowMs - lastNtpSyncMs_) < kNtpResyncMs) {
        return;
    }
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    ntpRequested_ = true;
    lastNtpSyncMs_ = nowMs;
    Serial.println("[NET] NTP sync requested (UTC)");
}

bool ApiClient::isWiFiConnected() const {
    return WiFi.status() == WL_CONNECTED;
}

int64_t ApiClient::currentEpoch() const {
    time_t now = time(nullptr);
    if (now < kMinValidEpoch) {
        return 0;
    }
    return static_cast<int64_t>(now) + serverEpochOffset_;
}

bool ApiClient::isTimeSynced() const {
    return currentEpoch() >= kMinValidEpoch;
}

bool ApiClient::isInBackoff(uint32_t nowMs) const {
    return static_cast<int32_t>(nowMs - nextAllowedRequestMs_) < 0;
}

String ApiClient::formatIsoUtc(int64_t epochSec) const {
    time_t t = static_cast<time_t>(epochSec);
    struct tm tmUtc;
    gmtime_r(&t, &tmUtc);
    char buf[25];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmUtc);
    return String(buf);
}

void ApiClient::recordSuccess() {
    serverOnline_ = true;
    backoffMs_ = kMinBackoffMs;
    nextAllowedRequestMs_ = 0;
}

void ApiClient::resetBackoff() {
    backoffMs_ = kMinBackoffMs;
    nextAllowedRequestMs_ = 0;
}

void ApiClient::recordFailure(uint32_t nowMs) {
    serverOnline_ = false;
    nextAllowedRequestMs_ = nowMs + backoffMs_;
    uint32_t nextBackoff = backoffMs_ * 2UL;
    backoffMs_ = nextBackoff > kMaxBackoffMs ? kMaxBackoffMs : nextBackoff;
}

bool ApiClient::signedRequest(const DeviceConfigData& cfg,
                              const char* method,
                              const String& path,
                              const String& body,
                              int& httpCodeOut,
                              String& responseOut) {
    httpCodeOut = -1;
    responseOut = "";

    if (!isWiFiConnected()) {
        return false;
    }
    if (!isTimeSynced()) {
        Serial.println("[NET] Skip " + path + ": waiting for NTP time sync");
        return false;
    }
    if (cfg.deviceSecret.length() == 0) {
        Serial.println("[NET] Skip " + path + ": deviceSecret is empty (use CONFIG SET deviceSecret=...)");
        return false;
    }

    String ts = String(static_cast<long long>(currentEpoch()));
    String canonical = cfg.deviceId + "\n" + ts + "\n" + String(method) + "\n" + path + "\n" + body;
    String signature = CryptoAuth::hmacSha256Hex(cfg.deviceSecret, canonical);

    String fullUrl = cfg.serverUrl + path;
    bool isHttps = fullUrl.startsWith("https://");
    WiFiClient* plainClient = nullptr;
    WiFiClientSecure* secureClient = nullptr;
    bool began = false;
    String errText = "";
    String dateHeader = "";

    {
        // Keep HTTPClient in inner scope so its destructor runs before client deletion.
        HTTPClient http;
        http.setConnectTimeout(kConnectTimeoutMs);
        http.setTimeout(kHttpTimeoutMs);
        http.setReuse(false);
        const char* headerKeys[] = {"Date"};
        http.collectHeaders(headerKeys, 1);

        if (isHttps) {
            secureClient = new WiFiClientSecure();
            secureClient->setInsecure();
            secureClient->setTimeout(kConnectTimeoutMs / 1000);
            began = http.begin(*secureClient, fullUrl);
        } else {
            plainClient = new WiFiClient();
            began = http.begin(*plainClient, fullUrl);
        }

        if (began) {
            http.addHeader("X-Device-Id", cfg.deviceId);
            http.addHeader("X-Timestamp", ts);
            http.addHeader("X-Signature", signature);
            if (strcmp(method, "POST") == 0) {
                http.addHeader("Content-Type", "application/json");
            }

            if (strcmp(method, "GET") == 0) {
                httpCodeOut = http.GET();
            } else if (strcmp(method, "POST") == 0) {
                httpCodeOut = http.POST(body);
            } else {
                httpCodeOut = http.sendRequest(method, body);
            }

            if (httpCodeOut > 0) {
                responseOut = http.getString();
                dateHeader = http.header("Date");
            } else {
                errText = http.errorToString(httpCodeOut);
            }
            http.end();
        }
    }

    delete secureClient;
    delete plainClient;

    // Continuously compensate Wokwi simulated clock drift using server Date header.
    bool clockAdjusted = false;
    if (dateHeader.length() > 0) {
        int64_t srvEpoch = parseHttpDateUtc(dateHeader);
        time_t rawLocal = time(nullptr);
        if (srvEpoch >= kMinValidEpoch && rawLocal >= kMinValidEpoch) {
            int64_t newOffset = srvEpoch - static_cast<int64_t>(rawLocal);
            int64_t delta = newOffset - serverEpochOffset_;
            if (delta > 5 || delta < -5) {
                clockAdjusted = true;
            }
            serverEpochOffset_ = newOffset;
        }
    }

    if (!began) {
        Serial.println("[NET] begin failed for " + fullUrl);
        recordFailure(millis());
        return false;
    }

    if (httpCodeOut >= 200 && httpCodeOut < 300) {
        recordSuccess();
        return true;
    }

    Serial.println("[NET] " + String(method) + " " + fullUrl + " failed, HTTP=" + String(httpCodeOut) +
                   (errText.length() > 0 ? (" (" + errText + ")") : ""));
    if (httpCodeOut == 401 && clockAdjusted) {
        Serial.println("[NET] Clock resynced from server Date header; retrying soon.");
        resetBackoff();
    } else {
        recordFailure(millis());
    }
    return false;
}

bool ApiClient::sendHeartbeat(const DeviceConfigData& cfg,
                              const char* firmwareVersion,
                              int64_t& serverEpochOut) {
    JsonDocument req;
    req["firmware"] = firmwareVersion;
    String body;
    serializeJson(req, body);

    int code = -1;
    String resp;
    if (!signedRequest(cfg, "POST", "/api/iot/heartbeat", body, code, resp)) {
        return false;
    }

    JsonDocument doc;
    if (deserializeJson(doc, resp) == DeserializationError::Ok && doc["serverEpoch"].is<int64_t>()) {
        serverEpochOut = doc["serverEpoch"].as<int64_t>();
        time_t rawLocal = time(nullptr);
        if (rawLocal >= kMinValidEpoch) {
            int64_t drift = serverEpochOut - static_cast<int64_t>(rawLocal);
            if (drift > 2 || drift < -2) {
                serverEpochOffset_ = drift;
            }
        }
    }
    return true;
}

size_t ApiClient::pollCommands(const DeviceConfigData& cfg,
                               ServerCommand* outCommands,
                               size_t maxCommands) {
    int code = -1;
    String resp;
    if (!signedRequest(cfg, "GET", "/api/iot/commands", "", code, resp)) {
        return 0;
    }

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok || !doc.is<JsonArray>()) {
        return 0;
    }

    size_t count = 0;
    for (JsonObject obj : doc.as<JsonArray>()) {
        if (count >= maxCommands) {
            break;
        }
        outCommands[count].nonce = obj["nonce"] | "";
        outCommands[count].deviceId = obj["deviceId"] | "";
        outCommands[count].doorId = obj["doorId"] | 0;
        outCommands[count].expiresAt = obj["expiresAt"] | 0LL;
        outCommands[count].tokenHash = obj["tokenHash"] | "";
        outCommands[count].signature = obj["signature"] | "";
        count++;
    }
    return count;
}

bool ApiClient::reportCommandResult(const DeviceConfigData& cfg,
                                    const String& nonce,
                                    const char* status,
                                    const String& reason) {
    JsonDocument req;
    req["status"] = status;
    req["reason"] = reason;
    String body;
    serializeJson(req, body);

    int code = -1;
    String resp;
    String path = "/api/iot/commands/" + nonce + "/result";
    return signedRequest(cfg, "POST", path, body, code, resp);
}

bool ApiClient::sendEventsBatch(const DeviceConfigData& cfg,
                                const QueuedEvent* events,
                                size_t count,
                                int& acceptedOut,
                                int& duplicatesOut,
                                int& rejectedOut) {
    if (events == nullptr || count == 0) {
        return true;
    }

    JsonDocument req;
    JsonArray arr = req["events"].to<JsonArray>();
    for (size_t i = 0; i < count; ++i) {
        JsonObject item = arr.add<JsonObject>();
        item["eventKey"] = events[i].eventKey;
        item["type"] = events[i].type;
        if (events[i].occurredAtEpoch >= kMinValidEpoch) {
            item["occurredAt"] = formatIsoUtc(events[i].occurredAtEpoch);
        }
        if (events[i].hasValue) {
            item["value"] = serialized(String(events[i].value, 2));
        }
        if (events[i].note[0] != '\0') {
            item["note"] = events[i].note;
        }
    }

    String body;
    serializeJson(req, body);

    int code = -1;
    String resp;
    if (!signedRequest(cfg, "POST", "/api/iot/events", body, code, resp)) {
        return false;
    }

    JsonDocument doc;
    if (deserializeJson(doc, resp) == DeserializationError::Ok) {
        acceptedOut = doc["accepted"] | 0;
        duplicatesOut = doc["duplicates"] | 0;
        rejectedOut = doc["rejected"] | 0;
    }
    return true;
}

bool ApiClient::checkRfid(const DeviceConfigData& cfg,
                          const String& uidHash,
                          bool& grantedOut,
                          String& reasonOut) {
    JsonDocument req;
    req["uidHash"] = uidHash;
    String body;
    serializeJson(req, body);

    int code = -1;
    String resp;
    if (!signedRequest(cfg, "POST", "/api/iot/rfid", body, code, resp)) {
        return false;
    }

    JsonDocument doc;
    if (deserializeJson(doc, resp) == DeserializationError::Ok) {
        grantedOut = doc["granted"] | false;
        reasonOut = doc["reason"] | "UNKNOWN";
        return true;
    }
    return false;
}
