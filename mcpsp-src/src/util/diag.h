
#ifndef MCPSP_UTIL_DIAG_H
#define MCPSP_UTIL_DIAG_H

// Long-run telemetry for the CI crash/leak harness (see
// .github/workflows/psp-render.yml and tools/report.py).
//
// Two gates, both must be open before anything is written:
//   1. compile time: DIAG_TELEMETRY. A delivery build switches it off with
//      `make EXTRA_CFLAGS=-DDIAG_TELEMETRY=0` -- only no-op inlines remain.
//   2. run time: data/autotest.txt must exist next to the EBOOT. A normal
//      player session never creates diag.txt.
//
// Cost: one call per main-loop iteration that bumps a counter and compares a
// timestamp, plus one file line every DIAG_INTERVAL seconds (~30s). No
// per-frame allocation, no string churn (one static line buffer).

#ifndef DIAG_TELEMETRY
#define DIAG_TELEMETRY 1
#endif

#if DIAG_TELEMETRY

void diagInit(void);

// Call once per main-loop iteration. screenId is the AppScreen enum value.
void diagFrame(int screenId);

// Writes one extra row tagged with an event name (e.g. "script_end").
void diagEvent(const char* name);

// Writes a trailing event row ("clean_exit", ...) and closes the file.
void diagShutdown(const char* reason);

bool diagActive(void);

#else

static inline void diagInit(void) {}
static inline void diagFrame(int) {}
static inline void diagEvent(const char*) {}
static inline void diagShutdown(const char*) {}
static inline bool diagActive(void) { return false; }

#endif

#endif
