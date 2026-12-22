package com.rackguard.rackguardserver.repository;

import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Repository;

import java.time.LocalDateTime;
import java.util.List;

@Repository
public class DbObjectsRepository extends BaseRepository {
    public record AnomalyRow(Integer eventId, String doorName, String roomName, String visitorName,
                             String eventType, LocalDateTime eventTime, String note) {}
    public record ActivePermission(Integer requestId, Integer userId, String visitorName, Integer roomId,
                                   String roomName, LocalDateTime startTime, LocalDateTime endTime) {}

    public DbObjectsRepository(JdbcTemplate jdbc) { super(jdbc); }

    public List<AnomalyRow> anomalies(LocalDateTime from, LocalDateTime to) {
        return jdbc.query("SELECT * FROM dbo.vw_Anomalies WHERE EventTime >= ? AND EventTime < ? ORDER BY EventTime DESC",
                (rs, n) -> new AnomalyRow(rs.getInt("EventId"), rs.getString("DoorName"), rs.getString("RoomName"),
                        rs.getString("VisitorName"), rs.getString("EventType"), ts(rs, "EventTime"), rs.getString("Note")),
                from, to);
    }

    public List<ActivePermission> activePermissions() {
        return jdbc.query("SELECT * FROM dbo.vw_ActivePermissions ORDER BY EndTime", (rs, n) -> new ActivePermission(
                rs.getInt("RequestId"), rs.getInt("UserId"), rs.getString("VisitorName"), rs.getInt("RoomId"),
                rs.getString("RoomName"), ts(rs, "StartTime"), ts(rs, "EndTime")));
    }

    public boolean ping() {
        try {
            return Integer.valueOf(1).equals(jdbc.queryForObject("SELECT 1", Integer.class));
        } catch (Exception e) {
            return false;
        }
    }
}
