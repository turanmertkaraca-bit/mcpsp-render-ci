## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 36 |
| run duration | 132s |
| game frames | 1 -> 8104 |
| peak heap | 20.44 MB |
| leak slope (settled, gated) | +10440 bytes/min (settled, t>=96s) |
| leak slope (all rows incl. worldgen, info only) | +1613148 bytes/min |
| min free system mem | 604 KB |
| hang verdict | OK |
| captured frames | 75 (75 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 604 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

