#ifndef DOOR_STATE_MACHINE_H
#define DOOR_STATE_MACHINE_H

#include <stdint.h>
#include "TelemetryMath.h"

enum class DoorState : uint8_t {
    LOCKED = 0,
    UNLOCKED_AUTHORIZED = 1,
    DOOR_OPEN = 2,
    ALARM = 3
};

const char* doorStateName(DoorState state);

struct DoorStepResult {
    DoorState state;
    bool latchUnlocked;
    bool emitDoorOpened;
    bool emitDoorClosed;
    bool emitDoorHeldOpen;
    bool emitTamper;
    bool emitExitButton;
    bool forcedEntryDetected;
    uint32_t doorOpenDurationSec;
    TelemetryMath::IncidentFlags incidents;
};

class DoorStateMachine {
public:
    DoorStateMachine();

    // Unlocks latch via valid server command or RFID authorization (BR-8, MF-29).
    void triggerAuthorizedUnlock(uint32_t nowMs, uint16_t unlockDurationSec);

    // Unlocks latch locally from inside exit button regardless of network (BR-9, MF-37).
    void triggerExitButton(uint32_t nowMs, uint16_t unlockDurationSec);

    // Advances FSM using debounced sensor readings and returns actuator/event outputs.
    DoorStepResult update(uint32_t nowMs,
                          bool doorOpenSensor,
                          bool tamperSensor,
                          bool tempAlarmActive,
                          uint16_t doorHoldMaxSec,
                          uint16_t unlockDurationSec);

    DoorState currentState() const { return state_; }
    bool isLatchUnlocked() const { return latchUnlocked_; }
    uint32_t currentOpenDurationSec(uint32_t nowMs) const;

private:
    static const uint16_t kAuthWindowSec = 15;

    DoorState state_;
    bool latchUnlocked_;
    uint32_t unlockStartMs_;
    uint16_t currentUnlockDurationSec_;

    bool authActive_;
    uint32_t authStartMs_;
    bool exitAuthActive_;
    uint32_t exitAuthStartMs_;

    bool pendingExitEvent_;
    bool wasDoorOpen_;
    bool wasTamper_;
    uint32_t doorOpenedAtMs_;
    bool doorHeldReported_;
    bool openingWasAuthorized_;
    bool openingWasExitButton_;
};

#endif  // DOOR_STATE_MACHINE_H
