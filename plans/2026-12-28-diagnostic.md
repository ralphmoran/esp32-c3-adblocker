# Diagnostic, 2026-12-28 (commit 7c44384)

## Measured on the board

| Check | Result |
|---|---|
| Ping, 50 packets | 0% loss, 11 ms average |
| Blocked lookup | 9 ms median, 16 ms max |
| Forwarded lookup | 22 ms median, 33 ms max (Quad9 direct: 15 ms) |
| 5 queries at once | 5 answered |
| 10 to 40 at once | only 6 or 7 answered |
| One stalled web client | 3 lookups timed out, then 1.8 s |

## Findings

| # | Severity | Problem | Where | Evidence | Fix |
|---|---|---|---|---|---|
| 1 | Critical | Cut-off multipart upload loops forever, before login | core `WebServer/Parsing.cpp` `_parseForm` | Read in library code; not run | DNS in its own task; patch or replace parser |
| 2 | High | Slow web client stalls DNS | `loop()` | Measured | Same DNS task; request deadline |
| 3 | High | Bursts over 6 queries are dropped | `forwardUpstream`, UDP queue | Measured | Non-blocking forwarding; drain queue fast |
| 4 | High | Update deletes the working list first | `beginBlocklistSwap` | Read in code | Keep list under half the filesystem |
| 5 | High | List download stops DNS until done | `fetchBlocklist` | Read in code | DNS task; total deadline |
| 6 | High | `docs/firmware.bin` is old, unprotected firmware | `docs/` | Strings checked | Delete or rebuild in CI |
| 7 | Medium | Answers over 1460 bytes arrive corrupted | `forwardUpstream` | Read in code | Set truncation flag |
| 8 | Medium | Partial blocklist can pass validation | upload and download paths | Read in code | Check writes and length |
| 9 | Medium | Sniffed password allows firmware install | plain HTTP, OTA | Read in code | Signed firmware, button to allow updates |
| 10 | Medium | `stats.json` built as one large String | `handleStats` | Read in code | Send in pieces |
| 11 | Low | DNS responses are treated as queries | `handleDns` | Read in code | Drop non-queries |
| 12 | Low | Bans can vanish after reboot; 96-device limit | ban and client tables | Read in code | Edit list directly; evict oldest |

## Order

1. Findings 1, 2, 3, 5: separate DNS task with non-blocking forwarding.
2. Findings 4, 8: safe blocklist updates.
3. Finding 6, then 7, 11, 12, 10.
4. Finding 9 before selling.

## Until fixed

- A hung board needs a power cycle.
- A secondary DNS in eero keeps internet working; some ads slip through.
- Don't enable automatic list updates with the large list.
