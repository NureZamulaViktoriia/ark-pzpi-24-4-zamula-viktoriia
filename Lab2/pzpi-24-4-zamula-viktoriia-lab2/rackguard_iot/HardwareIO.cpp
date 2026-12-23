#include "HardwareIO.h"

#include <math.h>

HardwareIO::HardwareIO()
    : dht_(kPinDht, DHT22),
      lastLatchUnlocked_(false),
      prevExitPressed_(false),
      buzzerActive_(false),
      beepUntilMs_(0),
      reed_{false, false, 0},
      tamper_{false, false, 0},
      exitBtn_{false, false, 0} {}

void HardwareIO::begin() {
    pinMode(kPinReed, INPUT_PULLUP);
    pinMode(kPinTamper, INPUT_PULLUP);
    pinMode(kPinExitBtn, INPUT_PULLUP);

    pinMode(kPinLedGreen, OUTPUT);
    pinMode(kPinLedRed, OUTPUT);
    pinMode(kPinLedBlue, OUTPUT);
    pinMode(kPinBuzzer, OUTPUT);

    digitalWrite(kPinLedGreen, LOW);
    digitalWrite(kPinLedRed, LOW);
    digitalWrite(kPinLedBlue, LOW);
    noTone(kPinBuzzer);

    dht_.begin();
    latchServo_.attach(kPinServo, 500, 2400);
    latchServo_.write(kServoLockedAngle);
    lastLatchUnlocked_ = false;

    uint32_t now = millis();
    bool reedRaw = (digitalRead(kPinReed) == HIGH);
    bool tamperRaw = (digitalRead(kPinTamper) == HIGH);
    bool exitRaw = (digitalRead(kPinExitBtn) == LOW);

    reed_ = {reedRaw, reedRaw, now};
    tamper_ = {tamperRaw, tamperRaw, now};
    exitBtn_ = {exitRaw, exitRaw, now};
    prevExitPressed_ = exitRaw;
}

bool HardwareIO::updateDebounced(DebouncedPin& pinState, bool currentRaw, uint32_t nowMs) {
    if (currentRaw != pinState.rawState) {
        pinState.rawState = currentRaw;
        pinState.lastChangeMs = nowMs;
    }
    if ((nowMs - pinState.lastChangeMs) >= kDebounceMs) {
        pinState.stableState = pinState.rawState;
    }
    return pinState.stableState;
}

SensorSnapshot HardwareIO::pollDigitalSensors(uint32_t nowMs) {
    // Reed & tamper: slide switch pin 1 -> GND, pin 2 -> GPIO (LOW = normal/closed, HIGH = open/triggered).
    bool reedRaw = (digitalRead(kPinReed) == HIGH);
    bool tamperRaw = (digitalRead(kPinTamper) == HIGH);
    // Exit button: momentary pushbutton to GND (LOW = pressed).
    bool exitRaw = (digitalRead(kPinExitBtn) == LOW);

    SensorSnapshot snap;
    snap.doorOpen = updateDebounced(reed_, reedRaw, nowMs);
    snap.tamperTriggered = updateDebounced(tamper_, tamperRaw, nowMs);
    bool exitNow = updateDebounced(exitBtn_, exitRaw, nowMs);
    snap.exitButtonPressedEdge = (exitNow && !prevExitPressed_);
    prevExitPressed_ = exitNow;
    return snap;
}

bool HardwareIO::readDht22(float& tempC, float& humidity) {
    float t = dht_.readTemperature();
    float h = dht_.readHumidity();
    if (isnan(t) || isnan(h)) {
        return false;
    }
    tempC = t;
    humidity = h;
    return true;
}

void HardwareIO::setLatchUnlocked(bool unlocked) {
    if (unlocked == lastLatchUnlocked_) {
        return;
    }
    lastLatchUnlocked_ = unlocked;
    latchServo_.write(unlocked ? kServoUnlockedAngle : kServoLockedAngle);
}

void HardwareIO::beepConfirm() {
    tone(kPinBuzzer, 2000);
    buzzerActive_ = true;
    beepUntilMs_ = millis() + 180;
}

void HardwareIO::updateIndicators(DoorState state, bool online, bool latchUnlocked, uint32_t nowMs) {
    bool isAlarm = (state == DoorState::ALARM);
    bool blinkOn = ((nowMs / 500UL) % 2UL) == 0UL;

    digitalWrite(kPinLedGreen, (latchUnlocked || state == DoorState::DOOR_OPEN) ? HIGH : LOW);
    digitalWrite(kPinLedRed, (isAlarm && blinkOn) ? HIGH : LOW);
    digitalWrite(kPinLedBlue, online ? HIGH : LOW);

    if (isAlarm) {
        bool alarmPulse = ((nowMs % 1000UL) < 250UL);
        if (alarmPulse && !buzzerActive_) {
            tone(kPinBuzzer, 1000);
            buzzerActive_ = true;
        } else if (!alarmPulse && buzzerActive_) {
            noTone(kPinBuzzer);
            buzzerActive_ = false;
        }
    } else if (buzzerActive_ && static_cast<int32_t>(nowMs - beepUntilMs_) >= 0) {
        noTone(kPinBuzzer);
        buzzerActive_ = false;
    }
}
