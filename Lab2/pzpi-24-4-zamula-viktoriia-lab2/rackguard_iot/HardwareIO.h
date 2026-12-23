#ifndef HARDWARE_IO_H
#define HARDWARE_IO_H

#include <Arduino.h>
#include <DHT.h>
#include <ESP32Servo.h>
#include <stdint.h>
#include "DoorStateMachine.h"

struct SensorSnapshot {
    bool doorOpen;
    bool tamperTriggered;
    bool exitButtonPressedEdge;
};

class HardwareIO {
public:
    static const uint8_t kPinDht = 4;
    static const uint8_t kPinServo = 13;
    static const uint8_t kPinBuzzer = 14;
    static const uint8_t kPinReed = 16;
    static const uint8_t kPinTamper = 17;
    static const uint8_t kPinExitBtn = 18;
    static const uint8_t kPinLedGreen = 25;
    static const uint8_t kPinLedRed = 26;
    static const uint8_t kPinLedBlue = 27;

    static const int kServoLockedAngle = 0;
    static const int kServoUnlockedAngle = 90;
    static const uint32_t kDebounceMs = 50;

    HardwareIO();

    void begin();
    SensorSnapshot pollDigitalSensors(uint32_t nowMs);
    bool readDht22(float& tempC, float& humidity);

    void setLatchUnlocked(bool unlocked);
    void beepConfirm();
    void updateIndicators(DoorState state, bool online, bool latchUnlocked, uint32_t nowMs);

private:
    struct DebouncedPin {
        bool rawState;
        bool stableState;
        uint32_t lastChangeMs;
    };

    bool updateDebounced(DebouncedPin& pinState, bool currentRaw, uint32_t nowMs);

    DHT dht_;
    Servo latchServo_;
    bool lastLatchUnlocked_;
    bool prevExitPressed_;
    bool buzzerActive_;
    uint32_t beepUntilMs_;

    DebouncedPin reed_;
    DebouncedPin tamper_;
    DebouncedPin exitBtn_;
};

#endif  // HARDWARE_IO_H
