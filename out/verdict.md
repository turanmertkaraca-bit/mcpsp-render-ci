## MCPSP render harness: FAIL

| metric | value |
| --- | --- |
| telemetry rows | 19 |
| run duration | 99s |
| game frames | 1 -> 6057 |
| peak heap | 14.32 MB |
| leak slope (settled, gated) | +566036 bytes/min (no settled mark: all rows after the first 60s) |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 45 (37 distinct) |
| identical tail | 1 frames |

- FAIL: heap grows 566036 bytes/min (0.35 MB over the 39s after the first 60s (NOT settled)) -- leak
- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash
- note: no `mark settled` reached in the diag stream, so the gate fell back to every row after the first 60s and this slope still carries worldgen -- add `wait <long>` + `mark settled` to the autotest script to gate on a settled number

