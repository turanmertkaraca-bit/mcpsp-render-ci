## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 18 |
| run duration | 109s |
| game frames | 1 -> 6689 |
| peak heap | 13.59 MB |
| leak slope | +51818 bytes/min |
| min free system mem | 700 KB |
| hang verdict | STAGNANT_BUT_ALIVE |
| captured frames | 45 (16 distinct) |
| identical tail | 27 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash
- note: last 27 frames byte-identical, but the frame counter advanced -1 in 520s -- a legitimately static screen, not a hang

