package com.rackguard.rackguardserver.service;

import com.rackguard.rackguardserver.model.AccessRequest;
import com.rackguard.rackguardserver.repository.EventRepository.Visit;
import com.rackguard.rackguardserver.service.AnalyticsService.Aggregate;
import com.rackguard.rackguardserver.service.AnalyticsService.Period;
import com.rackguard.rackguardserver.service.AnalyticsService.Stats;
import com.rackguard.rackguardserver.service.AnalyticsService.TemperatureSummary;
import com.rackguard.rackguardserver.util.Const;

import java.time.DayOfWeek;
import java.time.Duration;
import java.time.LocalDate;
import java.time.temporal.TemporalAdjusters;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;
import java.util.Map;
import java.util.stream.Collectors;

/**
 * Pure mathematical functions for visit analytics and telemetry processing (no DB access).
 */
public final class AnalyticsMath {
    private AnalyticsMath() {}

    public static List<Visit> validVisits(List<Visit> raw) {
        return raw.stream()
                .filter(v -> v.firstIn() != null && v.lastOut() != null && !v.lastOut().isBefore(v.firstIn()))
                .toList();
    }

    public static long visitDurationSeconds(Visit v) {
        return Duration.between(v.firstIn(), v.lastOut()).getSeconds();
    }

    public static LocalDate periodStart(LocalDate date, Period period) {
        return switch (period) {
            case DAY -> date;
            case WEEK -> date.with(TemporalAdjusters.previousOrSame(DayOfWeek.MONDAY));
            case MONTH -> date.withDayOfMonth(1);
        };
    }

    public static List<Aggregate> aggregateVisits(List<Visit> rawVisits, Period period) {
        return validVisits(rawVisits).stream()
                .collect(Collectors.groupingBy(
                        v -> Arrays.asList(periodStart(v.firstIn().toLocalDate(), period), v.roomId(), v.userId())))
                .entrySet().stream()
                .map(e -> new Aggregate(
                        (LocalDate) e.getKey().get(0),
                        (Integer) e.getKey().get(1),
                        (Integer) e.getKey().get(2),
                        e.getValue().size(),
                        e.getValue().stream().mapToLong(AnalyticsMath::visitDurationSeconds).sum()))
                .sorted(Comparator.comparing(Aggregate::periodStart)
                        .thenComparing(Aggregate::roomId, Comparator.nullsLast(Integer::compareTo))
                        .thenComparing(Aggregate::userId, Comparator.nullsLast(Integer::compareTo)))
                .toList();
    }

    public static double mean(double[] values) {
        if (values.length == 0) return 0.0;
        double sum = 0.0;
        for (double v : values) sum += v;
        return sum / values.length;
    }

    public static double median(double[] sorted) {
        if (sorted.length == 0) return 0.0;
        int mid = sorted.length / 2;
        return sorted.length % 2 == 1 ? sorted[mid] : (sorted[mid - 1] + sorted[mid]) / 2.0;
    }

    public static double nearestRankPercentile(double[] sorted, double percentile) {
        if (sorted.length == 0) return 0.0;
        int index = (int) Math.ceil((percentile / 100.0) * sorted.length) - 1;
        return sorted[Math.max(0, Math.min(index, sorted.length - 1))];
    }

    public static List<Integer> peakHours(List<Visit> visits, int limit) {
        return visits.stream()
                .collect(Collectors.groupingBy(v -> v.firstIn().getHour(), Collectors.counting()))
                .entrySet().stream()
                .sorted(Map.Entry.<Integer, Long>comparingByValue().reversed()
                        .thenComparing(Map.Entry.comparingByKey()))
                .limit(limit)
                .map(Map.Entry::getKey)
                .toList();
    }

    public static double rejectedShare(List<AccessRequest> requests) {
        if (requests.isEmpty()) return 0.0;
        long rejected = requests.stream().filter(r -> Const.REJECTED.equals(r.status())).count();
        return (double) rejected / requests.size();
    }

    public static Stats computeStats(List<Visit> rawVisits, List<AccessRequest> requests) {
        List<Visit> visits = validVisits(rawVisits);
        double[] durations = visits.stream()
                .mapToLong(AnalyticsMath::visitDurationSeconds)
                .sorted()
                .asDoubleStream()
                .toArray();
        return new Stats(
                visits.size(),
                mean(durations),
                median(durations),
                nearestRankPercentile(durations, 95.0),
                peakHours(visits, 3),
                rejectedShare(requests));
    }

    public static List<Double> movingAverage(List<Double> values, int window) {
        if (values.isEmpty() || window < 1) return List.of();
        List<Double> result = new ArrayList<>(values.size());
        double running = 0.0;
        for (int i = 0; i < values.size(); i++) {
            running += values.get(i);
            if (i >= window) running -= values.get(i - window);
            int count = Math.min(i + 1, window);
            result.add(round2(running / count));
        }
        return result;
    }

    public static List<Double> deviationsFromMean(List<Double> values) {
        if (values.isEmpty()) return List.of();
        double avg = values.stream().mapToDouble(Double::doubleValue).average().orElse(0.0);
        return values.stream().map(v -> round2(v - avg)).toList();
    }

    public static TemperatureSummary summarizeTemperature(List<Double> values, int window) {
        if (values.isEmpty()) return new TemperatureSummary(0.0, 0.0, 0.0, 0.0, 0.0);
        double avg = values.stream().mapToDouble(Double::doubleValue).average().orElse(0.0);
        double min = values.stream().mapToDouble(Double::doubleValue).min().orElse(0.0);
        double max = values.stream().mapToDouble(Double::doubleValue).max().orElse(0.0);
        List<Double> ma = movingAverage(values, window);
        double latestMa = ma.isEmpty() ? 0.0 : ma.get(ma.size() - 1);
        double maxDev = deviationsFromMean(values).stream().mapToDouble(Math::abs).max().orElse(0.0);
        return new TemperatureSummary(round2(avg), round2(min), round2(max), latestMa, round2(maxDev));
    }

    private static double round2(double v) {
        return Math.round(v * 100.0) / 100.0;
    }
}
