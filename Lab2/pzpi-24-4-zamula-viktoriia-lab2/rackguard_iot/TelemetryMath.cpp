#include "TelemetryMath.h"

#include <math.h>

namespace TelemetryMath {

double computeEma(double prevEma, double sample, double alpha, bool initialized) {
    if (isnan(sample)) {
        return prevEma;
    }
    double clampedAlpha = alpha;
    if (clampedAlpha < 0.05) {
        clampedAlpha = 0.05;
    } else if (clampedAlpha > 1.0) {
        clampedAlpha = 1.0;
    }
    if (!initialized || isnan(prevEma)) {
        return sample;
    }
    return clampedAlpha * sample + (1.0 - clampedAlpha) * prevEma;
}

double computeTempRateCPerMin(double prevTemp, double currTemp, uint32_t deltaMs) {
    if (deltaMs == 0 || isnan(prevTemp) || isnan(currTemp)) {
        return 0.0;
    }
    double deltaMin = static_cast<double>(deltaMs) / 60000.0;
    return (currTemp - prevTemp) / deltaMin;
}

bool evaluateTempAlarmHysteresis(double smoothedTemp, double thresholdC,
                                 double hysteresisC, bool currentlyAlarming) {
    if (isnan(smoothedTemp)) {
        return currentlyAlarming;
    }
    double safeHyst = hysteresisC < 0.0 ? 0.0 : hysteresisC;
    if (!currentlyAlarming) {
        return smoothedTemp > thresholdC;
    }
    return smoothedTemp > (thresholdC - safeHyst);
}

uint32_t computeDoorOpenDurationSec(uint32_t openedAtMs, uint32_t nowMs) {
    uint32_t elapsedMs = nowMs - openedAtMs;
    return elapsedMs / 1000UL;
}

bool isDoorHeldTooLong(uint32_t openDurationSec, uint16_t maxHoldSec) {
    return openDurationSec > static_cast<uint32_t>(maxHoldSec);
}

bool isCommandTtlValid(int64_t expiresAtEpoch, int64_t nowEpoch, bool timeSynced) {
    if (!timeSynced || nowEpoch <= 0) {
        return false;
    }
    return expiresAtEpoch > nowEpoch;
}

bool isAuthorizedWindowActive(uint32_t authStartMs, uint32_t nowMs, uint16_t windowSec) {
    uint32_t elapsedMs = nowMs - authStartMs;
    return elapsedMs <= static_cast<uint32_t>(windowSec) * 1000UL;
}

IncidentFlags detectLocalIncidents(const IncidentInput& input) {
    IncidentFlags flags;
    flags.forcedEntry = input.doorOpen && !input.authorized && !input.exitButtonAuthorized;
    flags.doorHeldOpen = input.doorOpen && isDoorHeldTooLong(input.doorOpenDurationSec, input.doorHoldMaxSec);
    flags.tamperAlert = input.tamperTriggered;
    flags.tempAlert = input.tempAlarmActive;
    return flags;
}

}  // namespace TelemetryMath
