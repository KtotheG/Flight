# Competitive acceptance baseline — Sporty's SKU 3171
Source: https://www.sportys.com/digital-air-traffic-desktop-display.html (reviewed 2026-12-07). User requires parity or better. All items below are acceptance requirements, not claims of implementation. Preserve AGENTS.md and existing constraints, native home Wi-Fi, <$125 hardware, no paid services.

| Capability | Acceptance |
|---|---|
| Always-on local traffic | Live positions, heading symbols, source timestamps, reconnect and stale handling |
| Details | Callsign, registration/type/operator where available, altitude, ground speed, track/heading distinction, distance, vertical rate; unknown explicitly |
| Flight plan | Origin/destination only from lawful free corroborated source; do not infer from track or imply filed plan access; document coverage gaps |
| Flight tracker/finder | Search callsign/registration/ICAO hex, select and follow aircraft, bounded history; distinguish local coverage from global search |
| Alerts | Configurable new aircraft and emergency alerts (7500/7600/7700 when reported), deduplicate, mute/test, stale suppression; informational only; verify board audio or document gap |
| Images | Lawfully licensed aircraft image lookup/cache and local custom photo upload via LAN; fallback silhouette; size/type validation |
| Map | Satellite/aerial imagery plus independently toggleable precipitation radar, timestamp/legend/opacity, smooth interaction |
| Range | Add 1, 2.5, 5, 10, 25, 30, 40, 50 NM without removing existing wider ranges; migrate persisted values safely |
| International | Traffic and imagery where providers permit, regional weather coverage explicitly indicated |
| Controls | Touchscreen and LAN phone, persistent settings, no subscription |

Beyond benchmark: real night lights and solar transition, selectable radar ring colors, nearest airport and favorites, METAR/TAF/ATIS/ASOS/AWOS where available, cached imagery, explicit relocation, colorblind-friendly labels and contrast. No operational navigation or emergency-response reliance. Validate each with production callback tests and live provider evidence, distinguish missing data from offline. Do not delay Wi-Fi critical path; parallelize feature feasibility and UI tests. No purchase or paid API. If free provider licensing/coverage or board audio prevents parity, report explicit gap rather than silently omit.
