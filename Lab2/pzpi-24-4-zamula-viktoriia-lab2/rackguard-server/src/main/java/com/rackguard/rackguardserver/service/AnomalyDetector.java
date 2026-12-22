package com.rackguard.rackguardserver.service;

import com.rackguard.rackguardserver.model.AccessRequest;
import com.rackguard.rackguardserver.model.DoorEvent;
import com.rackguard.rackguardserver.util.Const;

import java.time.Duration;
import java.time.LocalDateTime;
import java.util.Optional;

/**
 * Pure anomaly detection rules (BR-13) without database access.
 */
public final class AnomalyDetector {
    public record Result(Integer userId, Integer requestId, boolean anomaly, String note) {}

    private AnomalyDetector() {}

    public static Result evaluate(String eventType, LocalDateTime eventTime, Double value, String rawNote,
                                  Optional<DoorEvent> lastAuthorization, Optional<AccessRequest> linkedRequest,
                                  Optional<DoorEvent> lastOpened, double temperatureThresholdC) {
        Integer userId = null;
        Integer requestId = null;
        boolean anomaly = false;
        String note = rawNote;

        switch (eventType) {
            case Const.OPENED -> {
                if (lastAuthorization.isEmpty()) {
                    anomaly = true;
                    note = "ANOMALY:OPEN_WITHOUT_COMMAND";
                } else {
                    userId = lastAuthorization.get().userId();
                    requestId = lastAuthorization.get().requestId();
                    boolean outside = linkedRequest
                            .map(r -> eventTime.isBefore(r.startTime()) || eventTime.isAfter(r.endTime()))
                            .orElse(false);
                    if (outside) {
                        anomaly = true;
                        note = "ANOMALY:OUTSIDE_WINDOW";
                    }
                }
            }
            case Const.CLOSED -> {
                if (lastOpened.isPresent()) {
                    userId = lastOpened.get().userId();
                    requestId = lastOpened.get().requestId();
                    long seconds = Duration.between(lastOpened.get().eventTime(), eventTime).getSeconds();
                    if (seconds > Const.OPEN_TOO_LONG_SECONDS) {
                        anomaly = true;
                        note = "ANOMALY:OPEN_TOO_LONG:" + seconds + "s";
                    }
                }
            }
            case Const.TAMPER -> {
                anomaly = true;
                note = "ANOMALY:TAMPER";
            }
            case Const.TEMPERATURE -> {
                if (value != null && !Double.isNaN(value)) {
                    note = "temp=" + value;
                    if (value > temperatureThresholdC) {
                        anomaly = true;
                        note = "ANOMALY:TEMP_HIGH temp=" + value;
                    }
                }
            }
            default -> { }
        }

        if (note != null && note.length() > 255) note = note.substring(0, 255);
        return new Result(userId, requestId, anomaly, note);
    }
}
