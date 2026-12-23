#ifndef DEVICE_CONFIG_H
#define DEVICE_CONFIG_H

#include <Arduino.h>
#include <Preferences.h>
#include <stdint.h>

struct DeviceConfigData {
    String wifiSsid;
    String wifiPassword;
    String serverUrl;
    String deviceId;
    String deviceSecret;
    uint16_t doorId;
    uint16_t heartbeatIntervalSec;
    float tempThresholdC;
    float tempHysteresisC;
    float emaAlpha;
    uint16_t doorHoldMaxSec;
    uint16_t unlockDurationSec;
    bool requireBleToken;
};

class DeviceConfig {
public:
    DeviceConfig();

    void load();
    void save() const;
    void resetDefaults();

    // Validates and updates a single parameter by key, persisting to NVS on success.
    bool setParam(const String& key, const String& value, String& errorOut);

    // Prints current settings with sensitive fields masked.
    void printConfig(Stream& out) const;

    const DeviceConfigData& data() const { return data_; }

private:
    static DeviceConfigData defaultConfig();
    static bool parseStrictFloat(const String& raw, float& out);
    static bool parseStrictUInt16(const String& raw, uint16_t& out);
    static bool parseStrictBool(const String& raw, bool& out);
    static String maskSecret(const String& secret);

    DeviceConfigData data_;
};

#endif  // DEVICE_CONFIG_H
