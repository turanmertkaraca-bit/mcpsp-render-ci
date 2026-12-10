## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 16 |
| run duration | 68s |
| game frames | 1 -> 4118 |
| peak heap | 13.97 MB |
| leak slope | +2967 bytes/min |
| min free system mem | 700 KB |
| hang verdict | STAGNANT_BUT_ALIVE |
| captured frames | 45 (10 distinct) |
| identical tail | 22 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash
- note: last 22 frames byte-identical, but the frame counter advanced -1 in 420s -- a legitimately static screen, not a hang

