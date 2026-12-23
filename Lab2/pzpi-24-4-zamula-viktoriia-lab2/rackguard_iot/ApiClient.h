#ifndef API_CLIENT_H
#define API_CLIENT_H

#include <Arduino.h>
#include <stdint.h>
#include "DeviceConfig.h"
#include "EventBuffer.h"

struct ServerCommand {
    String nonce;
    String deviceId;
    uint16_t doorId;
    int64_t expiresAt;
    String tokenHash;
    String signature;
};

class ApiClient {
public:
    static const size_t kMaxCommandsPerPoll = 4;

    ApiClient();

    void begin(const DeviceConfigData& cfg);
    void ensureWiFi(const DeviceConfigData& cfg, uint32_t nowMs);
    void syncTimeIfNeeded(uint32_t nowMs, bool force);

    bool isWiFiConnected() const;
    bool isTimeSynced() const;
    bool isServerOnline() const { return serverOnline_; }
    bool isInBackoff(uint32_t nowMs) const;
    void resetBackoff();
    int64_t currentEpoch() const;
    String formatIsoUtc(int64_t epochSec) const;

    bool sendHeartbeat(const DeviceConfigData& cfg, const char* firmwareVersion, int64_t& serverEpochOut);
    size_t pollCommands(const DeviceConfigData& cfg, ServerCommand* outCommands, size_t maxCommands);
    bool reportCommandResult(const DeviceConfigData& cfg,
                             const String& nonce,
                             const char* status,
                             const String& reason);
    bool sendEventsBatch(const DeviceConfigData& cfg,
                         const QueuedEvent* events,
                         size_t count,
                         int& acceptedOut,
                         int& duplicatesOut,
                         int& rejectedOut);
    bool checkRfid(const DeviceConfigData& cfg,
                   const String& uidHash,
                   bool& grantedOut,
                   String& reasonOut);

private:
    bool signedRequest(const DeviceConfigData& cfg,
                       const char* method,
                       const String& path,
                       const String& body,
                       int& httpCodeOut,
                       String& responseOut);
    void recordSuccess();
    void recordFailure(uint32_t nowMs);

    bool serverOnline_;
    bool ntpRequested_;
    uint32_t lastWifiAttemptMs_;
    uint32_t lastNtpSyncMs_;
    uint32_t nextAllowedRequestMs_;
    uint32_t backoffMs_;
    int64_t serverEpochOffset_;
};

#endif  // API_CLIENT_H
