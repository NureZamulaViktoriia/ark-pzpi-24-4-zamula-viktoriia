package com.rackguard.rackguardserver.service;

import com.rackguard.rackguardserver.model.DoorEvent;
import com.rackguard.rackguardserver.repository.DbObjectsRepository;
import com.rackguard.rackguardserver.repository.DbObjectsRepository.AnomalyRow;
import com.rackguard.rackguardserver.repository.EventRepository;
import com.rackguard.rackguardserver.repository.RequestRepository;
import com.rackguard.rackguardserver.store.AppData.Prefs;
import com.rackguard.rackguardserver.util.Const;
import org.springframework.stereotype.Service;

import java.time.LocalDate;
import java.time.LocalDateTime;
import java.time.OffsetDateTime;
import java.util.ArrayList;
import java.util.List;

@Service
public class AnalyticsService {
    public enum Period { DAY, WEEK, MONTH }
    public record Aggregate(LocalDate periodStart, Integer roomId, Integer userId, int visits, long totalSeconds) {}
    public record Stats(int visitCount, double meanSeconds, double medianSeconds, double p95Seconds,
                        List<Integer> peakHours, double rejectedShare) {}
    public record TempPoint(Integer doorId, OffsetDateTime time, double value, double movingAverage,
                            double deviationFromMean, String unit) {}
    public record TemperatureSummary(double mean, double min, double max, double latestMovingAverage,
                                     double maxAbsDeviation) {}
    public record Dashboard(Stats stats, int anomalyCount, List<AnomalyRow> recentAnomalies,
                            List<EventService.DeviceStatus> devices, List<TempPoint> temperature,
                            TemperatureSummary temperatureSummary, List<SystemService.CertView> certificateWarnings) {}

    private static final int TEMP_MOVING_AVG_WINDOW = 3;

    private final EventRepository events;
    private final RequestRepository requests;
    private final DbObjectsRepository db;
    private final EventService eventService;
    private final SystemService system;
    private final PrefsService prefs;

    public AnalyticsService(EventRepository events, RequestRepository requests, DbObjectsRepository db,
                            EventService eventService, SystemService system, PrefsService prefs) {
        this.events = events;
        this.requests = requests;
        this.db = db;
        this.eventService = eventService;
        this.system = system;
        this.prefs = prefs;
    }

    public List<Aggregate> aggregate(LocalDateTime from, LocalDateTime to, Period period) {
        return AnalyticsMath.aggregateVisits(events.findVisits(from, to), period);
    }

    public Stats stats(LocalDateTime from, LocalDateTime to) {
        return AnalyticsMath.computeStats(events.findVisits(from, to), requests.findBetween(from, to));
    }

    public Dashboard dashboard(LocalDateTime from, LocalDateTime to, Integer adminId) {
        Prefs p = prefs.get(adminId);
        List<AnomalyRow> anomalies = db.anomalies(from, to);

        List<DoorEvent> rawTempEvents = new ArrayList<>();
        List<Double> values = new ArrayList<>();
        for (DoorEvent e : events.find(new EventRepository.Filter(from, to, null, null, Const.TEMPERATURE))) {
            double c = parseTemp(e.note());
            if (!Double.isNaN(c)) {
                rawTempEvents.add(e);
                values.add(prefs.temperature(c, p));
            }
        }

        List<Double> ma = AnalyticsMath.movingAverage(values, TEMP_MOVING_AVG_WINDOW);
        List<Double> devs = AnalyticsMath.deviationsFromMean(values);
        String unit = prefs.temperatureUnit(p);
        List<TempPoint> temps = new ArrayList<>(values.size());
        for (int i = 0; i < values.size(); i++) {
            DoorEvent e = rawTempEvents.get(i);
            temps.add(new TempPoint(e.doorId(), prefs.toOffset(e.eventTime(), p),
                    values.get(i), ma.get(i), devs.get(i), unit));
        }

        TemperatureSummary tempSummary = AnalyticsMath.summarizeTemperature(values, TEMP_MOVING_AVG_WINDOW);
        return new Dashboard(stats(from, to), anomalies.size(), anomalies.stream().limit(10).toList(),
                eventService.devices(p), temps, tempSummary, system.certificateWarnings());
    }

    private static double parseTemp(String note) {
        int i = note == null ? -1 : note.lastIndexOf("temp=");
        try { return i < 0 ? Double.NaN : Double.parseDouble(note.substring(i + 5).trim()); }
        catch (NumberFormatException e) { return Double.NaN; }
    }
}
