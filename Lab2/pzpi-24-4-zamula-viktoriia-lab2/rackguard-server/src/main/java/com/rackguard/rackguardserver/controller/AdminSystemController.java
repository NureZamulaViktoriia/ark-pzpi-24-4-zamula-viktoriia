package com.rackguard.rackguardserver.controller;

import com.rackguard.rackguardserver.security.Auth;
import com.rackguard.rackguardserver.service.*;
import com.rackguard.rackguardserver.store.AppData;
import io.swagger.v3.oas.annotations.tags.Tag;
import jakarta.validation.Valid;
import jakarta.validation.constraints.Max;
import jakarta.validation.constraints.Min;
import jakarta.validation.constraints.NotBlank;
import org.springframework.format.annotation.DateTimeFormat;
import org.springframework.web.bind.annotation.*;

import java.time.LocalDateTime;
import java.util.List;

@RestController
@RequestMapping("/api/admin")
@Tag(name = "Admin: system and GDPR")
public class AdminSystemController {
    public record CertBody(@NotBlank String kind, @NotBlank String subject, @Min(1) @Max(3650) int validDays) {}
    public record RestoreBody(String confirm) {}

    private final SystemService system;
    private final GdprService gdpr;
    private final EventService events;
    private final PrefsService prefs;

    public AdminSystemController(SystemService system, GdprService gdpr, EventService events, PrefsService prefs) {
        this.system = system;
        this.gdpr = gdpr;
        this.events = events;
        this.prefs = prefs;
    }

    @GetMapping("/settings") public AppData.Settings settings() { return system.settings(); }
    @PutMapping("/settings") public AppData.Settings settings(@RequestBody AppData.Settings s) { return system.updateSettings(s, Auth.userId()); }

    @GetMapping("/backups") public List<AppData.Backup> backups() { return system.backups(); }
    @PostMapping("/backups") public AppData.Backup backup() { return system.createBackup("MANUAL", Auth.userId()); }
    @PostMapping("/backups/{id}/restore")
    public void restore(@PathVariable Integer id, @RequestBody RestoreBody b) { system.restore(id, b.confirm(), Auth.userId()); }

    @GetMapping("/certificates") public List<SystemService.CertView> certs() { return system.certificates(); }
    @PostMapping("/certificates")
    public AppData.Cert issue(@Valid @RequestBody CertBody b) { return system.issueCertificate(b.kind(), b.subject(), b.validDays(), Auth.userId()); }
    @PostMapping("/certificates/{id}/revoke") public void revoke(@PathVariable Integer id) { system.revokeCertificate(id, Auth.userId()); }

    @GetMapping("/health")
    public EventService.Health health() { return events.health(prefs.get(Auth.userId())); }

    @GetMapping("/audit")
    public SystemService.AuditPage audit(
            @RequestParam(required = false) @DateTimeFormat(iso = DateTimeFormat.ISO.DATE_TIME) LocalDateTime from,
            @RequestParam(required = false) @DateTimeFormat(iso = DateTimeFormat.ISO.DATE_TIME) LocalDateTime to,
            @RequestParam(required = false) Integer actorId,
            @RequestParam(required = false) String action,
            @RequestParam(defaultValue = "0") int page,
            @RequestParam(required = false) Integer size) {
        return system.audit(from, to, actorId, action, page, size);
    }

    @GetMapping("/gdpr/requests") public List<AppData.GdprRequest> gdprRequests() { return gdpr.listAll(); }
    @PostMapping("/gdpr/requests/{id}/execute")
    public AppData.GdprRequest execute(@PathVariable Integer id) { return gdpr.execute(Auth.userId(), id); }
}
