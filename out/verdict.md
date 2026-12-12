## MCPSP render harness: PASS

| metric | value |
| --- | --- |
| telemetry rows | 35 |
| run duration | 121s |
| game frames | 1 -> 7401 |
| peak heap | 12.37 MB |
| leak slope (settled, gated) | +180101 bytes/min (no settled mark: all rows after the first 60s) |
| min free system mem | 700 KB |
| hang verdict | OK |
| captured frames | 45 (45 distinct) |
| identical tail | 1 frames |

- WARN: free system memory is only 700 KB at its low-water mark (flat, so this is the pool size, not a leak -- watch for allocation failures)
- WARN: heap grows 180101 bytes/min over the 61s after the first 60s (NOT settled) -- watch
- note: PPSSPP was stopped by the harness after the capture window (exit status 0) -- expected, not a crash
- note: no `mark settled` reached in the diag stream, so the gate fell back to every row after the first 60s and this slope still carries worldgen -- add `wait <long>` + `mark settled` to the autotest script to gate on a settled number

