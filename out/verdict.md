## MCPSP render harness: FAIL

| metric | value |
| --- | --- |
| telemetry rows | 17 |
| run duration | 97s |
| game frames | 1 -> 5917 |
| peak heap | 11.69 MB |
| leak slope | +1989 bytes/min |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 45 (45 distinct) |
| identical tail | 1 frames |

- FAIL: system free memory fell to 700 KB
- FAIL: telemetry stops at t=97s but the capture window ran to 900s -- the main loop stopped iterating (hard hang)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

