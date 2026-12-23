#ifndef TELEMETRY_MATH_H
#define TELEMETRY_MATH_H

#include <stdint.h>

namespace TelemetryMath {

struct IncidentInput {
    bool doorOpen;
    bool authorized;
    bool exitButtonAuthorized;
    uint32_t doorOpenDurationSec;
    uint16_t doorHoldMaxSec;
    bool tamperTriggered;
    bool tempAlarmActive;
};

struct IncidentFlags {
    bool forcedEntry;
    bool doorHeldOpen;
    bool tamperAlert;
    bool tempAlert;

    bool any() const {
        return forcedEntry || doorHeldOpen || tamperAlert || tempAlert;
    }
};

// Computes exponential moving average (EMA) for sensor smoothing.
double computeEma(double prevEma, double sample, double alpha, bool initialized);

// Computes temperature rate of change in degrees Celsius per minute (dT / dt).
double computeTempRateCPerMin(double prevTemp, double currTemp, uint32_t deltaMs);

// Evaluates overheat alarm state with hysteresis to prevent threshold chatter.
bool evaluateTempAlarmHysteresis(double smoothedTemp, double thresholdC,
                                 double hysteresisC, bool currentlyAlarming);

// Calculates elapsed door open duration in seconds (wrap-around safe for 32-bit millis).
uint32_t computeDoorOpenDurationSec(uint32_t openedAtMs, uint32_t nowMs);

// Returns true when door has been open longer than allowed threshold (BR-13).
bool isDoorHeldTooLong(uint32_t openDurationSec, uint16_t maxHoldSec);

// Validates server command TTL against synchronized UTC epoch time (BR-7, MF-28).
bool isCommandTtlValid(int64_t expiresAtEpoch, int64_t nowEpoch, bool timeSynced);

// Checks whether a local authorized entry window is still active.
bool isAuthorizedWindowActive(uint32_t authStartMs, uint32_t nowMs, uint16_t windowSec);

// Deterministically evaluates local security and environmental incidents.
IncidentFlags detectLocalIncidents(const IncidentInput& input);

}  // namespace TelemetryMath

#endif  // TELEMETRY_MATH_H
