#include "DoorStateMachine.h"

const char* doorStateName(DoorState state) {
    switch (state) {
        case DoorState::LOCKED:
            return "LOCKED";
        case DoorState::UNLOCKED_AUTHORIZED:
            return "UNLOCKED_AUTHORIZED";
        case DoorState::DOOR_OPEN:
            return "DOOR_OPEN";
        case DoorState::ALARM:
            return "ALARM";
        default:
            return "UNKNOWN";
    }
}

DoorStateMachine::DoorStateMachine()
    : state_(DoorState::LOCKED),
      latchUnlocked_(false),
      unlockStartMs_(0),
      currentUnlockDurationSec_(5),
      authActive_(false),
      authStartMs_(0),
      exitAuthActive_(false),
      exitAuthStartMs_(0),
      pendingExitEvent_(false),
      wasDoorOpen_(false),
      wasTamper_(false),
      doorOpenedAtMs_(0),
      doorHeldReported_(false),
      openingWasAuthorized_(false),
      openingWasExitButton_(false) {}

void DoorStateMachine::triggerAuthorizedUnlock(uint32_t nowMs, uint16_t unlockDurationSec) {
    latchUnlocked_ = true;
    unlockStartMs_ = nowMs;
    currentUnlockDurationSec_ = unlockDurationSec;
    authActive_ = true;
    authStartMs_ = nowMs;
}

void DoorStateMachine::triggerExitButton(uint32_t nowMs, uint16_t unlockDurationSec) {
    latchUnlocked_ = true;
    unlockStartMs_ = nowMs;
    currentUnlockDurationSec_ = unlockDurationSec;
    exitAuthActive_ = true;
    exitAuthStartMs_ = nowMs;
    pendingExitEvent_ = true;
}

uint32_t DoorStateMachine::currentOpenDurationSec(uint32_t nowMs) const {
    if (!wasDoorOpen_) {
        return 0;
    }
    return TelemetryMath::computeDoorOpenDurationSec(doorOpenedAtMs_, nowMs);
}

DoorStepResult DoorStateMachine::update(uint32_t nowMs,
                                        bool doorOpenSensor,
                                        bool tamperSensor,
                                        bool tempAlarmActive,
                                        uint16_t doorHoldMaxSec,
                                        uint16_t unlockDurationSec) {
    DoorStepResult result;
    result.state = state_;
    result.latchUnlocked = latchUnlocked_;
    result.emitDoorOpened = false;
    result.emitDoorClosed = false;
    result.emitDoorHeldOpen = false;
    result.emitTamper = false;
    result.emitExitButton = false;
    result.forcedEntryDetected = false;
    result.doorOpenDurationSec = 0;

    if (pendingExitEvent_) {
        result.emitExitButton = true;
        pendingExitEvent_ = false;
    }

    // Auto-relock latch after configured duration (MF-29).
    if (latchUnlocked_) {
        uint16_t activeDur = currentUnlockDurationSec_ > 0 ? currentUnlockDurationSec_ : unlockDurationSec;
        if (!TelemetryMath::isAuthorizedWindowActive(unlockStartMs_, nowMs, activeDur)) {
            latchUnlocked_ = false;
        }
    }

    // Expire authorization windows after 15 seconds (aligned with server Const.AUTHORIZATION_WINDOW_SECONDS).
    uint16_t authWin = unlockDurationSec > kAuthWindowSec ? unlockDurationSec : kAuthWindowSec;
    if (authActive_ && !TelemetryMath::isAuthorizedWindowActive(authStartMs_, nowMs, authWin)) {
        authActive_ = false;
    }
    if (exitAuthActive_ && !TelemetryMath::isAuthorizedWindowActive(exitAuthStartMs_, nowMs, authWin)) {
        exitAuthActive_ = false;
    }

    // Detect door opening edge.
    if (doorOpenSensor && !wasDoorOpen_) {
        wasDoorOpen_ = true;
        doorOpenedAtMs_ = nowMs;
        doorHeldReported_ = false;
        openingWasAuthorized_ = authActive_;
        openingWasExitButton_ = exitAuthActive_;
        result.emitDoorOpened = true;
        if (!openingWasAuthorized_ && !openingWasExitButton_) {
            result.forcedEntryDetected = true;
        }
    } else if (!doorOpenSensor && wasDoorOpen_) {
        // Detect door closing edge.
        result.doorOpenDurationSec = TelemetryMath::computeDoorOpenDurationSec(doorOpenedAtMs_, nowMs);
        wasDoorOpen_ = false;
        doorHeldReported_ = false;
        openingWasAuthorized_ = false;
        openingWasExitButton_ = false;
        authActive_ = false;
        exitAuthActive_ = false;
        result.emitDoorClosed = true;
    }

    // Compute current open duration and trigger one-shot hold-open warning.
    if (wasDoorOpen_) {
        result.doorOpenDurationSec = TelemetryMath::computeDoorOpenDurationSec(doorOpenedAtMs_, nowMs);
        if (!doorHeldReported_ && TelemetryMath::isDoorHeldTooLong(result.doorOpenDurationSec, doorHoldMaxSec)) {
            doorHeldReported_ = true;
            result.emitDoorHeldOpen = true;
        }
    }

    // Detect tamper sensor activation edge (MF-31).
    if (tamperSensor && !wasTamper_) {
        result.emitTamper = true;
    }
    wasTamper_ = tamperSensor;

    TelemetryMath::IncidentInput incIn;
    incIn.doorOpen = wasDoorOpen_;
    incIn.authorized = openingWasAuthorized_;
    incIn.exitButtonAuthorized = openingWasExitButton_;
    incIn.doorOpenDurationSec = result.doorOpenDurationSec;
    incIn.doorHoldMaxSec = doorHoldMaxSec;
    incIn.tamperTriggered = tamperSensor;
    incIn.tempAlarmActive = tempAlarmActive;

    result.incidents = TelemetryMath::detectLocalIncidents(incIn);

    if (result.incidents.any()) {
        state_ = DoorState::ALARM;
    } else if (wasDoorOpen_) {
        state_ = DoorState::DOOR_OPEN;
    } else if (latchUnlocked_) {
        state_ = DoorState::UNLOCKED_AUTHORIZED;
    } else {
        state_ = DoorState::LOCKED;
    }

    result.state = state_;
    result.latchUnlocked = latchUnlocked_;
    return result;
}
