## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 49 |
| run duration | 256s |
| game frames | 1 -> 15904 |
| peak heap | 15.51 MB |
| leak slope (settled, gated) | +7488 bytes/min (settled, t>=95s) |
| leak slope (all rows incl. worldgen, info only) | +172132 bytes/min |
| min free system mem | 604 KB |
| hang verdict | OK |
| captured frames | 75 (75 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 604 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

