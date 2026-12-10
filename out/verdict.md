## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 19 |
| run duration | 122s |
| game frames | 1 -> 7521 |
| peak heap | 13.52 MB |
| leak slope | -7996 bytes/min |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 45 (45 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

