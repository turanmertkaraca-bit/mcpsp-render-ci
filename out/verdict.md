## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 45 |
| run duration | 200s |
| game frames | 1 -> 12304 |
| peak heap | 13.24 MB |
| leak slope (settled, gated) | +18216 bytes/min (settled, t>=97s) |
| leak slope (all rows incl. worldgen, info only) | +243299 bytes/min |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 75 (75 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

