package com.rackguard.rackguardserver.repository;

import org.springframework.jdbc.core.ConnectionCallback;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.jdbc.support.GeneratedKeyHolder;
import org.springframework.jdbc.support.KeyHolder;

import java.sql.*;
import java.time.LocalDateTime;
import java.util.*;

public abstract class BaseRepository {
    protected final JdbcTemplate jdbc;

    protected BaseRepository(JdbcTemplate jdbc) { this.jdbc = jdbc; }

    protected int insertReturningId(String sql, String idColumn, Object... args) {
        KeyHolder holder = new GeneratedKeyHolder();
        jdbc.update(con -> {
            PreparedStatement ps = con.prepareStatement(sql, new String[]{idColumn});
            for (int i = 0; i < args.length; i++) {
                Object arg = args[i];
                if (arg instanceof LocalDateTime ldt) ps.setTimestamp(i + 1, Timestamp.valueOf(ldt));
                else ps.setObject(i + 1, arg);
            }
            return ps;
        }, holder);
        return Objects.requireNonNull(holder.getKey()).intValue();
    }

    protected List<String> callProc(String call, Object... args) {
        return jdbc.execute((ConnectionCallback<List<String>>) con -> {
            try (CallableStatement cs = con.prepareCall(call)) {
                for (int i = 0; i < args.length; i++) {
                    Object arg = args[i];
                    if (arg instanceof LocalDateTime ldt) cs.setTimestamp(i + 1, Timestamp.valueOf(ldt));
                    else cs.setObject(i + 1, arg);
                }
                List<String> messages = new ArrayList<>();
                boolean hasResult = cs.execute();
                collectWarnings(cs, messages);
                while (hasResult || cs.getUpdateCount() != -1) {
                    if (hasResult) {
                        try (ResultSet rs = cs.getResultSet()) {
                            while (rs != null && rs.next()) { /* drain result set */ }
                        }
                    }
                    collectWarnings(cs, messages);
                    hasResult = cs.getMoreResults();
                    collectWarnings(cs, messages);
                }
                collectWarnings(cs, messages);
                return messages;
            }
        });
    }

    private static void collectWarnings(CallableStatement cs, List<String> messages) throws SQLException {
        for (SQLWarning w = cs.getWarnings(); w != null; w = w.getNextWarning()) {
            if (w.getMessage() != null && !w.getMessage().isBlank()) messages.add(w.getMessage());
        }
        cs.clearWarnings();
    }

    protected static LocalDateTime ts(ResultSet rs, String col) throws SQLException {
        return rs.getObject(col, LocalDateTime.class);
    }

    protected static Integer intOrNull(ResultSet rs, String col) throws SQLException {
        int v = rs.getInt(col);
        return rs.wasNull() ? null : v;
    }
}
