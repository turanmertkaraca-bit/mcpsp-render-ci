## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 34 |
| run duration | 255s |
| game frames | 1 -> 15778 |
| peak heap | 13.57 MB |
| leak slope | +237393 bytes/min |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 45 (45 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- WARN: heap grows 237393 bytes/min -- watch
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

