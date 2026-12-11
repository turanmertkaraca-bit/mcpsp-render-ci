## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 31 |
| run duration | 168s |
| game frames | 1 -> 10381 |
| peak heap | 12.24 MB |
| leak slope | +256539 bytes/min |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 45 (45 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- WARN: heap grows 256539 bytes/min -- watch
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash

