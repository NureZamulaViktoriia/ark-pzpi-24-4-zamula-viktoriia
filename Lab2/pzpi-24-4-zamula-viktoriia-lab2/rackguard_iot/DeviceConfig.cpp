#include "DeviceConfig.h"

#include <math.h>
#include <stdlib.h>

namespace {
const char* kPrefsNamespace = "rackguard";
}

DeviceConfig::DeviceConfig() : data_(defaultConfig()) {}

DeviceConfigData DeviceConfig::defaultConfig() {
    DeviceConfigData cfg;
    cfg.wifiSsid = "Wokwi-GUEST";
    cfg.wifiPassword = "";
    cfg.serverUrl = "http://host.wokwi.internal:8080";
    cfg.deviceId = "esp32-door-1";
    cfg.deviceSecret = "";
    cfg.doorId = 1;
    cfg.heartbeatIntervalSec = 30;
    cfg.tempThresholdC = 30.0f;
    cfg.tempHysteresisC = 2.0f;
    cfg.emaAlpha = 0.30f;
    cfg.doorHoldMaxSec = 60;
    cfg.unlockDurationSec = 5;
    cfg.requireBleToken = false;
    return cfg;
}

void DeviceConfig::load() {
    DeviceConfigData def = defaultConfig();
    Preferences prefs;
    if (!prefs.begin(kPrefsNamespace, true)) {
        data_ = def;
        return;
    }

    data_.wifiSsid = prefs.getString("wifiSsid", def.wifiSsid);
    data_.wifiPassword = prefs.getString("wifiPass", def.wifiPassword);
    data_.serverUrl = prefs.getString("serverUrl", def.serverUrl);
    data_.deviceId = prefs.getString("deviceId", def.deviceId);
    data_.deviceSecret = prefs.getString("devSecret", def.deviceSecret);
    data_.doorId = prefs.getUShort("doorId", def.doorId);
    data_.heartbeatIntervalSec = prefs.getUShort("hbIntSec", def.heartbeatIntervalSec);
    data_.tempThresholdC = prefs.getFloat("tempThrC", def.tempThresholdC);
    data_.tempHysteresisC = prefs.getFloat("tempHystC", def.tempHysteresisC);
    data_.emaAlpha = prefs.getFloat("emaAlpha", def.emaAlpha);
    data_.doorHoldMaxSec = prefs.getUShort("holdMaxSec", def.doorHoldMaxSec);
    data_.unlockDurationSec = prefs.getUShort("unlockSec", def.unlockDurationSec);
    data_.requireBleToken = prefs.getBool("reqBleTok", def.requireBleToken);
    prefs.end();
}

void DeviceConfig::save() const {
    Preferences prefs;
    if (!prefs.begin(kPrefsNamespace, false)) {
        return;
    }
    prefs.putString("wifiSsid", data_.wifiSsid);
    prefs.putString("wifiPass", data_.wifiPassword);
    prefs.putString("serverUrl", data_.serverUrl);
    prefs.putString("deviceId", data_.deviceId);
    prefs.putString("devSecret", data_.deviceSecret);
    prefs.putUShort("doorId", data_.doorId);
    prefs.putUShort("hbIntSec", data_.heartbeatIntervalSec);
    prefs.putFloat("tempThrC", data_.tempThresholdC);
    prefs.putFloat("tempHystC", data_.tempHysteresisC);
    prefs.putFloat("emaAlpha", data_.emaAlpha);
    prefs.putUShort("holdMaxSec", data_.doorHoldMaxSec);
    prefs.putUShort("unlockSec", data_.unlockDurationSec);
    prefs.putBool("reqBleTok", data_.requireBleToken);
    prefs.end();
}

void DeviceConfig::resetDefaults() {
    Preferences prefs;
    if (prefs.begin(kPrefsNamespace, false)) {
        prefs.clear();
        prefs.end();
    }
    data_ = defaultConfig();
    save();
}

bool DeviceConfig::parseStrictFloat(const String& raw, float& out) {
    String trimmed = raw;
    trimmed.trim();
    if (trimmed.length() == 0) {
        return false;
    }
    char* endPtr = nullptr;
    float val = strtof(trimmed.c_str(), &endPtr);
    if (endPtr == trimmed.c_str() || *endPtr != '\0' || isnan(val) || isinf(val)) {
        return false;
    }
    out = val;
    return true;
}

bool DeviceConfig::parseStrictUInt16(const String& raw, uint16_t& out) {
    String trimmed = raw;
    trimmed.trim();
    if (trimmed.length() == 0 || trimmed.startsWith("-")) {
        return false;
    }
    char* endPtr = nullptr;
    unsigned long val = strtoul(trimmed.c_str(), &endPtr, 10);
    if (endPtr == trimmed.c_str() || *endPtr != '\0' || val > 65535UL) {
        return false;
    }
    out = static_cast<uint16_t>(val);
    return true;
}

bool DeviceConfig::parseStrictBool(const String& raw, bool& out) {
    String v = raw;
    v.trim();
    v.toLowerCase();
    if (v == "1" || v == "true" || v == "on") {
        out = true;
        return true;
    }
    if (v == "0" || v == "false" || v == "off") {
        out = false;
        return true;
    }
    return false;
}

bool DeviceConfig::setParam(const String& key, const String& value, String& errorOut) {
    String k = key;
    k.trim();
    String v = value;
    v.trim();

    if (k == "wifiSsid") {
        if (v.length() < 1 || v.length() > 32) {
            errorOut = "wifiSsid length must be 1..32";
            return false;
        }
        data_.wifiSsid = v;
    } else if (k == "wifiPassword") {
        if (v.length() > 64) {
            errorOut = "wifiPassword length must be 0..64";
            return false;
        }
        data_.wifiPassword = v;
    } else if (k == "serverUrl") {
        if ((!v.startsWith("http://") && !v.startsWith("https://")) || v.length() > 128) {
            errorOut = "serverUrl must start with http:// or https:// (max 128 chars)";
            return false;
        }
        while (v.endsWith("/")) {
            v.remove(v.length() - 1);
        }
        data_.serverUrl = v;
    } else if (k == "deviceId") {
        if (v.length() < 1 || v.length() > 64) {
            errorOut = "deviceId length must be 1..64";
            return false;
        }
        data_.deviceId = v;
    } else if (k == "deviceSecret") {
        if (v.length() > 128) {
            errorOut = "deviceSecret length must be 0..128";
            return false;
        }
        data_.deviceSecret = v;
    } else if (k == "doorId") {
        uint16_t num = 0;
        if (!parseStrictUInt16(v, num) || num < 1) {
            errorOut = "doorId must be integer 1..65535";
            return false;
        }
        data_.doorId = num;
    } else if (k == "heartbeatIntervalSec") {
        uint16_t num = 0;
        if (!parseStrictUInt16(v, num) || num < 5 || num > 300) {
            errorOut = "heartbeatIntervalSec must be 5..300";
            return false;
        }
        data_.heartbeatIntervalSec = num;
    } else if (k == "tempThresholdC") {
        float num = 0.0f;
        if (!parseStrictFloat(v, num) || num < 10.0f || num > 80.0f) {
            errorOut = "tempThresholdC must be 10.0..80.0";
            return false;
        }
        data_.tempThresholdC = num;
    } else if (k == "tempHysteresisC") {
        float num = 0.0f;
        if (!parseStrictFloat(v, num) || num < 0.5f || num > 10.0f) {
            errorOut = "tempHysteresisC must be 0.5..10.0";
            return false;
        }
        data_.tempHysteresisC = num;
    } else if (k == "emaAlpha") {
        float num = 0.0f;
        if (!parseStrictFloat(v, num) || num < 0.05f || num > 1.0f) {
            errorOut = "emaAlpha must be 0.05..1.00";
            return false;
        }
        data_.emaAlpha = num;
    } else if (k == "doorHoldMaxSec") {
        uint16_t num = 0;
        if (!parseStrictUInt16(v, num) || num < 5 || num > 600) {
            errorOut = "doorHoldMaxSec must be 5..600";
            return false;
        }
        data_.doorHoldMaxSec = num;
    } else if (k == "unlockDurationSec") {
        uint16_t num = 0;
        if (!parseStrictUInt16(v, num) || num < 1 || num > 60) {
            errorOut = "unlockDurationSec must be 1..60";
            return false;
        }
        data_.unlockDurationSec = num;
    } else if (k == "requireBleToken") {
        bool flag = false;
        if (!parseStrictBool(v, flag)) {
            errorOut = "requireBleToken must be true/false or 1/0";
            return false;
        }
        data_.requireBleToken = flag;
    } else {
        errorOut = "unknown parameter: " + k;
        return false;
    }

    save();
    return true;
}

String DeviceConfig::maskSecret(const String& secret) {
    if (secret.length() == 0) {
        return "<empty>";
    }
    return "<set, " + String(secret.length()) + " chars>";
}

void DeviceConfig::printConfig(Stream& out) const {
    out.println("=== RackGuard Device Config (NVS) ===");
    out.println("  wifiSsid             = " + data_.wifiSsid);
    out.println("  wifiPassword         = " + maskSecret(data_.wifiPassword));
    out.println("  serverUrl            = " + data_.serverUrl);
    out.println("  deviceId             = " + data_.deviceId);
    out.println("  deviceSecret         = " + maskSecret(data_.deviceSecret));
    out.println("  doorId               = " + String(data_.doorId));
    out.println("  heartbeatIntervalSec = " + String(data_.heartbeatIntervalSec));
    out.println("  tempThresholdC       = " + String(data_.tempThresholdC, 2));
    out.println("  tempHysteresisC      = " + String(data_.tempHysteresisC, 2));
    out.println("  emaAlpha             = " + String(data_.emaAlpha, 2));
    out.println("  doorHoldMaxSec       = " + String(data_.doorHoldMaxSec));
    out.println("  unlockDurationSec    = " + String(data_.unlockDurationSec));
    out.println("  requireBleToken      = " + String(data_.requireBleToken ? "true" : "false"));
    out.println("=====================================");
}
