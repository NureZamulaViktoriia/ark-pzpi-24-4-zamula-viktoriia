#include <Arduino.h>

#include "ApiClient.h"
#include "CryptoAuth.h"
#include "DeviceConfig.h"
#include "DoorStateMachine.h"
#include "EventBuffer.h"
#include "HardwareIO.h"
#include "TelemetryMath.h"

namespace {

const char* kFirmwareVersion = "1.0.0";
const uint32_t kSensorPollMs = 200UL;       // MF-30
const uint32_t kDhtReadMs = 5000UL;         // Local sampling for EMA and dT/dt
const uint32_t kCommandPollMs = 2000UL;     // MF-26
const uint32_t kEventFlushMs = 2000UL;
const uint32_t kBleTokenTtlMs = 60000UL;
const size_t kEventBatchSize = 8;

DeviceConfig configMgr;
HardwareIO hw;
DoorStateMachine doorFsm;
EventBuffer eventBuf;
ApiClient net;
CryptoAuth::NonceCache nonceCache;

// Telemetry mathematical state.
bool emaInitialized = false;
double smoothedTempC = 0.0;
double prevSmoothedTempC = 0.0;
double tempRateCPerMin = 0.0;
float lastRawTempC = 0.0f;
float lastHumidity = 0.0f;
bool tempAlarmActive = false;

// Local BLE token simulation state (BR-8, MF-35).
String activeBleToken = "";
uint32_t activeBleTokenSetMs = 0;

// Non-blocking scheduler timestamps.
uint32_t lastSensorPollMs = 0;
uint32_t lastDhtReadMs = 0;
uint32_t lastTempReportMs = 0;
uint32_t lastHeartbeatMs = 0;
uint32_t lastCommandPollMs = 0;
uint32_t lastEventFlushMs = 0;

String serialLineBuffer;

void enqueueEvent(const char* type, bool hasValue, double value, const String& note) {
    int64_t ts = net.currentEpoch();
    eventBuf.push(configMgr.data().deviceId.c_str(), type, ts, hasValue, value, note.c_str());
    Serial.println("[EVENT] Queued type=" + String(type) +
                   (hasValue ? (" val=" + String(value, 2)) : "") +
                   (note.length() > 0 ? (" note=" + note) : "") +
                   " (buf=" + String(eventBuf.size()) + ")");
}

void printHelp() {
    Serial.println("=== RackGuard ESP32 Serial CLI ===");
    Serial.println("  CONFIG SHOW                 - show active NVS parameters");
    Serial.println("  CONFIG SET <key>=<value>    - validate, apply, and save to NVS");
    Serial.println("  CONFIG RESET                - restore factory defaults in NVS");
    Serial.println("  STATUS                      - print FSM state, telemetry, network");
    Serial.println("  TOKEN <rawBleToken>         - provide local BLE token (BR-8)");
    Serial.println("  RFID <tagUid>               - verify RFID tag via /api/iot/rfid");
    Serial.println("  HELP                        - show this command list");
    Serial.println("==================================");
}

void printStatus(uint32_t nowMs) {
    Serial.println("=== RackGuard Device Status ===");
    Serial.println("  Firmware     : " + String(kFirmwareVersion));
    Serial.println("  FSM State    : " + String(doorStateName(doorFsm.currentState())));
    Serial.println("  Latch        : " + String(doorFsm.isLatchUnlocked() ? "UNLOCKED" : "LOCKED"));
    Serial.println("  Door Open Sec: " + String(doorFsm.currentOpenDurationSec(nowMs)));
    Serial.println("  Temp Raw/EMA : " + String(lastRawTempC, 2) + " C / " +
                   String(smoothedTempC, 2) + " C (rate=" + String(tempRateCPerMin, 2) + " C/min)");
    Serial.println("  Temp Alarm   : " + String(tempAlarmActive ? "ACTIVE" : "NORMAL"));
    Serial.println("  Humidity     : " + String(lastHumidity, 1) + " %");
    Serial.println("  Wi-Fi / NTP  : " + String(net.isWiFiConnected() ? "UP" : "DOWN") + " / " +
                   String(net.isTimeSynced() ? String(static_cast<long long>(net.currentEpoch())) : "UNSYNCED"));
    Serial.println("  Server Online: " + String(net.isServerOnline() ? "YES" : "NO"));
    Serial.println("  Event Buffer : " + String(eventBuf.size()) + "/" + String(EventBuffer::kCapacity) +
                   " (dropped=" + String(eventBuf.droppedCount()) + ")");
    Serial.println("===============================");
}

void handleRfidCommand(const String& uid, uint32_t nowMs) {
    if (uid.length() == 0) {
        Serial.println("[CLI] Usage: RFID <tagUid>");
        return;
    }
    String uidHash = CryptoAuth::sha256Base64UrlUid(uid);
    Serial.println("[RFID] Checking hash=" + uidHash);
    bool granted = false;
    String reason;
    if (!net.checkRfid(configMgr.data(), uidHash, granted, reason)) {
        Serial.println("[RFID] Server unreachable (fail-closed per BR-10)");
        return;
    }
    Serial.println("[RFID] Result: granted=" + String(granted ? "true" : "false") + " reason=" + reason);
    if (granted) {
        doorFsm.triggerAuthorizedUnlock(nowMs, configMgr.data().unlockDurationSec);
        hw.beepConfirm();
    }
}

void handleSerialCommand(const String& rawLine, uint32_t nowMs) {
    String line = rawLine;
    line.trim();
    if (line.length() == 0) {
        return;
    }

    if (line.equalsIgnoreCase("HELP")) {
        printHelp();
    } else if (line.equalsIgnoreCase("STATUS")) {
        printStatus(nowMs);
    } else if (line.equalsIgnoreCase("CONFIG SHOW")) {
        configMgr.printConfig(Serial);
    } else if (line.equalsIgnoreCase("CONFIG RESET")) {
        configMgr.resetDefaults();
        Serial.println("[CFG] Factory defaults restored and saved to NVS.");
        configMgr.printConfig(Serial);
    } else if (line.startsWith("CONFIG SET ") || line.startsWith("config set ")) {
        String kv = line.substring(11);
        int eq = kv.indexOf('=');
        if (eq <= 0) {
            Serial.println("[CFG] Invalid syntax. Use: CONFIG SET key=value");
            return;
        }
        String key = kv.substring(0, eq);
        String val = kv.substring(eq + 1);
        String err;
        if (configMgr.setParam(key, val, err)) {
            Serial.println("[CFG] Updated and saved to NVS: " + key);
            if (key == "wifiSsid" || key == "wifiPassword") {
                net.begin(configMgr.data());
            } else if (key == "serverUrl" || key == "deviceId" || key == "deviceSecret" || key == "doorId") {
                net.resetBackoff();
                lastHeartbeatMs = 0;
            }
        } else {
            Serial.println("[CFG] Validation error: " + err);
        }
    } else if (line.startsWith("TOKEN ") || line.startsWith("token ")) {
        activeBleToken = line.substring(6);
        activeBleToken.trim();
        activeBleTokenSetMs = nowMs;
        Serial.println("[BLE] Local session token stored (valid 60s).");
    } else if (line.startsWith("RFID ") || line.startsWith("rfid ")) {
        String uid = line.substring(5);
        uid.trim();
        handleRfidCommand(uid, nowMs);
    } else {
        Serial.println("[CLI] Unknown command: " + line + " (type HELP)");
    }
}

void pollSerialCli(uint32_t nowMs) {
    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            handleSerialCommand(serialLineBuffer, nowMs);
            serialLineBuffer = "";
        } else if (serialLineBuffer.length() < 192) {
            serialLineBuffer += c;
        }
    }
}

bool verifyAndExecuteCommand(const ServerCommand& cmd, uint32_t nowMs) {
    const DeviceConfigData& cfg = configMgr.data();
    String rejectReason = "";

    if (!net.isTimeSynced()) {
        rejectReason = "TIME_UNSYNCED";
    } else if (cmd.nonce.length() == 0) {
        rejectReason = "EMPTY_NONCE";
    } else if (nonceCache.contains(cmd.nonce)) {
        rejectReason = "REPLAY_NONCE";
    } else if (cmd.deviceId != cfg.deviceId || cmd.doorId != cfg.doorId) {
        rejectReason = "DOOR_MISMATCH";
    } else if (!TelemetryMath::isCommandTtlValid(cmd.expiresAt, net.currentEpoch(), net.isTimeSynced())) {
        rejectReason = "EXPIRED_TTL";
    } else {
        // Canonical signature payload matches RequestService.open() on server.
        String signedPayload = cmd.nonce + "|" + cmd.deviceId + "|" + String(cmd.doorId) + "|" +
                               String(static_cast<long long>(cmd.expiresAt)) + "|" + cmd.tokenHash;
        String expectedSig = CryptoAuth::hmacSha256Hex(cfg.deviceSecret, signedPayload);
        String actualSig = cmd.signature;
        actualSig.toLowerCase();
        if (!CryptoAuth::safeEquals(expectedSig, actualSig)) {
            rejectReason = "BAD_SIGNATURE";
        } else if (cfg.requireBleToken) {
            bool tokenFresh = (activeBleToken.length() > 0) && ((nowMs - activeBleTokenSetMs) <= kBleTokenTtlMs);
            String providedHash = tokenFresh ? CryptoAuth::sha256Hex(activeBleToken) : "";
            String expectedHash = cmd.tokenHash;
            expectedHash.toLowerCase();
            if (!tokenFresh || !CryptoAuth::safeEquals(providedHash, expectedHash)) {
                rejectReason = "BLE_TOKEN_MISMATCH";
            }
        }
    }

    if (rejectReason.length() > 0) {
        Serial.println("[CMD] REJECTED nonce=" + cmd.nonce + " reason=" + rejectReason);
        net.reportCommandResult(cfg, cmd.nonce, "REJECTED", rejectReason);
        enqueueEvent("Failure", false, 0.0, "CMD_REJECTED:" + rejectReason + " nonce=" + cmd.nonce);
        return false;
    }

    nonceCache.remember(cmd.nonce);
    activeBleToken = "";
    doorFsm.triggerAuthorizedUnlock(nowMs, cfg.unlockDurationSec);
    hw.beepConfirm();
    Serial.println("[CMD] EXECUTED nonce=" + cmd.nonce + " unlockSec=" + String(cfg.unlockDurationSec));
    net.reportCommandResult(cfg, cmd.nonce, "EXECUTED", "OK");
    return true;
}

void processTemperatureTelemetry(uint32_t nowMs) {
    float rawTemp = 0.0f;
    float hum = 0.0f;
    if (!hw.readDht22(rawTemp, hum)) {
        Serial.println("[DHT] Failed to read DHT22");
        return;
    }

    const DeviceConfigData& cfg = configMgr.data();
    uint32_t deltaMs = (lastDhtReadMs == 0) ? 0 : (nowMs - lastDhtReadMs);
    lastRawTempC = rawTemp;
    lastHumidity = hum;

    prevSmoothedTempC = smoothedTempC;
    smoothedTempC = TelemetryMath::computeEma(smoothedTempC, rawTemp, cfg.emaAlpha, emaInitialized);
    tempRateCPerMin = emaInitialized
                          ? TelemetryMath::computeTempRateCPerMin(prevSmoothedTempC, smoothedTempC, deltaMs)
                          : 0.0;
    emaInitialized = true;

    bool prevAlarm = tempAlarmActive;
    tempAlarmActive = TelemetryMath::evaluateTempAlarmHysteresis(
        smoothedTempC, cfg.tempThresholdC, cfg.tempHysteresisC, tempAlarmActive);

    Serial.println("[TEMP] raw=" + String(rawTemp, 2) + "C ema=" + String(smoothedTempC, 2) +
                   "C rate=" + String(tempRateCPerMin, 2) + "C/min thr=" +
                   String(cfg.tempThresholdC, 1) + "C alarm=" + String(tempAlarmActive ? "1" : "0"));

    bool alarmChanged = (tempAlarmActive != prevAlarm);
    uint32_t reportIntervalMs = static_cast<uint32_t>(cfg.heartbeatIntervalSec) * 1000UL;
    if (alarmChanged || lastTempReportMs == 0 || (nowMs - lastTempReportMs) >= reportIntervalMs) {
        lastTempReportMs = nowMs;
        String note = "raw=" + String(rawTemp, 2) +
                      ",ema=" + String(smoothedTempC, 2) +
                      ",rate=" + String(tempRateCPerMin, 2) +
                      "C/min,alarm=" + String(tempAlarmActive ? "1" : "0");
        enqueueEvent("Temperature", true, smoothedTempC, note);
    }
}

void processSensorsAndFsm(uint32_t nowMs) {
    const DeviceConfigData& cfg = configMgr.data();
    SensorSnapshot snap = hw.pollDigitalSensors(nowMs);

    if (snap.exitButtonPressedEdge) {
        // Inside exit button works unconditionally, even offline (BR-9, MF-37).
        doorFsm.triggerExitButton(nowMs, cfg.unlockDurationSec);
        hw.beepConfirm();
        Serial.println("[DOOR] Exit button pressed (offline-safe unlock)");
    }

    DoorState prevState = doorFsm.currentState();
    DoorStepResult step = doorFsm.update(
        nowMs, snap.doorOpen, snap.tamperTriggered, tempAlarmActive,
        cfg.doorHoldMaxSec, cfg.unlockDurationSec);

    hw.setLatchUnlocked(step.latchUnlocked);
    hw.updateIndicators(step.state, net.isServerOnline(), step.latchUnlocked, nowMs);

    if (step.state != prevState) {
        Serial.println("[FSM] State transition: " + String(doorStateName(prevState)) +
                       " -> " + String(doorStateName(step.state)));
    }
    if (step.emitExitButton) {
        enqueueEvent("ExitButton", false, 0.0, "inside_exit_button");
    }
    if (step.emitDoorOpened) {
        String note = step.forcedEntryDetected ? "FORCED_ENTRY_LOCAL" : "authorized_open";
        enqueueEvent("DoorOpened", false, 0.0, note);
    }
    if (step.emitDoorHeldOpen) {
        enqueueEvent("ReedState", false, 0.0,
                     "DOOR_HELD_OPEN:" + String(step.doorOpenDurationSec) + "s");
    }
    if (step.emitDoorClosed) {
        enqueueEvent("DoorClosed", false, 0.0,
                     "openSec=" + String(step.doorOpenDurationSec));
    }
    if (step.emitTamper) {
        enqueueEvent("Tamper", false, 0.0, "enclosure_tamper_triggered");
    }
}

void flushEventBuffer() {
    if (eventBuf.isEmpty()) {
        return;
    }
    QueuedEvent batch[kEventBatchSize];
    size_t count = eventBuf.peekBatch(batch, kEventBatchSize);
    if (count == 0) {
        return;
    }
    int accepted = 0;
    int duplicates = 0;
    int rejected = 0;
    if (net.sendEventsBatch(configMgr.data(), batch, count, accepted, duplicates, rejected)) {
        eventBuf.popBatch(count);
        Serial.println("[SYNC] Events sent=" + String(count) +
                       " accepted=" + String(accepted) +
                       " dup=" + String(duplicates) +
                       " rej=" + String(rejected) +
                       " remaining=" + String(eventBuf.size()));
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println();
    Serial.println("========================================");
    Serial.println("  RackGuard IoT Controller (ESP32)");
    Serial.println("  Firmware v" + String(kFirmwareVersion));
    Serial.println("========================================");

    configMgr.load();
    configMgr.printConfig(Serial);
    hw.begin();
    net.begin(configMgr.data());
    printHelp();
}

void loop() {
    uint32_t nowMs = millis();

    pollSerialCli(nowMs);
    net.ensureWiFi(configMgr.data(), nowMs);
    net.syncTimeIfNeeded(nowMs, false);

    if ((nowMs - lastSensorPollMs) >= kSensorPollMs) {
        lastSensorPollMs = nowMs;
        processSensorsAndFsm(nowMs);
    }

    if (lastDhtReadMs == 0 || (nowMs - lastDhtReadMs) >= kDhtReadMs) {
        processTemperatureTelemetry(nowMs);
        lastDhtReadMs = nowMs;
    }

    if (net.isWiFiConnected() && net.isTimeSynced() && !net.isInBackoff(nowMs)) {
        uint32_t hbMs = static_cast<uint32_t>(configMgr.data().heartbeatIntervalSec) * 1000UL;
        if (lastHeartbeatMs == 0 || (nowMs - lastHeartbeatMs) >= hbMs) {
            lastHeartbeatMs = nowMs;
            int64_t serverEpoch = 0;
            if (net.sendHeartbeat(configMgr.data(), kFirmwareVersion, serverEpoch)) {
                Serial.println("[HB] Heartbeat OK, serverEpoch=" + String(static_cast<long long>(serverEpoch)));
            }
        }

        if (!net.isInBackoff(nowMs) && (nowMs - lastCommandPollMs) >= kCommandPollMs) {
            lastCommandPollMs = nowMs;
            ServerCommand cmds[ApiClient::kMaxCommandsPerPoll];
            size_t n = net.pollCommands(configMgr.data(), cmds, ApiClient::kMaxCommandsPerPoll);
            for (size_t i = 0; i < n; ++i) {
                verifyAndExecuteCommand(cmds[i], nowMs);
            }
        }

        if (!net.isInBackoff(nowMs) && (nowMs - lastEventFlushMs) >= kEventFlushMs) {
            lastEventFlushMs = nowMs;
            flushEventBuffer();
        }
    }
}
