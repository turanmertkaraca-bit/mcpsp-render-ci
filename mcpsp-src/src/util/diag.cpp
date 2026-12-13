
#include "util/diag.h"

#if DIAG_TELEMETRY

#include <pspkernel.h>
#include <pspsysmem.h>
#include <malloc.h>

#include <cstdio>

#include "platform/path.h"
#include "world/level/world.h"
#include "world/level/level.h"

// Owned elsewhere; declared here so this TU does not drag in the GUI headers.
extern World  g_world;
extern bool   g_worldBuilt;
extern Level  g_level;
extern float  g_gameSeconds;
extern bool   g_gameFrozen;

extern bool g_invOpen;
extern bool g_craftOpen;
extern bool g_armorOpen;
extern bool g_chestOpen;
extern bool g_furnaceOpen;
extern bool g_paused;
extern bool g_optionsOpen;
extern bool g_deadScreen;

extern unsigned int g_blockOomDrops;

// Entity-list ceiling drops (see the guard in Level::addEntity). A non-zero
// value means the 256-entity cap fired: either a genuine unbounded list or a
// very busy survival scene, and `ents=` will have plateaued instead of climbing.
// It is in the log rather than a printf because the game's printf never reaches
// out/ppsspp.log -- see the HANDOFF landmines.
extern unsigned int g_entityCapDrops;

// Memory-tier flags. These matter because low-memory mode silently forces
// smooth lighting off, which in turn disables ambient occlusion -- so a build
// can look "flat" purely because of the memory tier it booted into.
extern int  g_lowMemPsp;
extern int  g_lowMemHeap;
extern bool g_smoothLighting;

// One row every 10s of GUEST clock, plus one row immediately after every state
// change so the log is a state timeline and not a guess.
//
// This is guest time, and the CI guest runs under llvmpipe at roughly 0.15
// guest-seconds per wall-second, so a 30s interval meant only 4-5 samples in a
// whole 900s capture -- not enough for report.py to fit a settled leak slope
// (it wants 3 points over a 30s span), which is why the gate kept falling back
// to the ungated post-60s window and tripping on worldgen. 10s gives 3x the
// samples for the same wall budget; mallinfo() runs once per sample either way,
// so the cost is unchanged.
#define DIAG_INTERVAL_US 10000000u
// mallinfo() walks the heap, so it is not free. Folding it into the running
// peak every 32 iterations is ~1 Hz at 30 fps: enough resolution for a peak,
// small enough to stay out of the frame budget.
#define DIAG_PEAK_EVERY  32u

static FILE*        s_fp     = 0;
static bool         s_armed  = 0;
static bool         s_failed = 0;
static unsigned int s_frames = 0;      // monotonic main-loop iterations
static unsigned int s_ivFrames = 0;    // iterations since the last sample
static unsigned int s_nowUs  = 0;
static unsigned int s_lastSampleUs = 0;
static unsigned int s_lastIterUs   = 0;
static unsigned int s_timeMs = 0;      // monotonic, wrap-safe using real deltas
static unsigned int s_peakHeap = 0;
static unsigned int s_minSysFreeK = 0;
static int          s_lastState = -1;
static bool         s_haveSample = false;
static bool         s_firstIter  = true;
static unsigned int s_stalls = 0;

// Index == the integer this module writes; tools/report.py maps it back.
static const char* const kStateName[] = {
    "title", "worlds", "delete", "create", "join", "addserver", "options",
    "game",
    "game.inv", "game.paused", "game.options", "game.dead", "game.craft",
    "game.chest", "game.furnace", "game.armor", "other"
};
#define DIAG_STATES ((int)(sizeof(kStateName) / sizeof(kStateName[0])))

static int stateCode(int screenId) {
    if (screenId == 7) {                       // SCREEN_GAME
        if (g_deadScreen)  return 11;
        if (g_invOpen)     return 8;
        if (g_craftOpen)   return 12;
        if (g_chestOpen)   return 13;
        if (g_furnaceOpen) return 14;
        if (g_armorOpen)   return 15;
        if (g_optionsOpen) return 10;
        if (g_paused)      return 9;
        return 7;
    }
    if (screenId >= 0 && screenId <= 6) return screenId;
    return 16;
}

static const char* stateName(int code) {
    return (code >= 0 && code < DIAG_STATES) ? kStateName[code] : "other";
}

// sceKernelGetSystemTimeLow() wraps every ~71 min and the run is 15, so treat
// the difference as signed and accumulate: t= stays monotonic in the file.
static void clockAdvance(void) {
    const unsigned int now = sceKernelGetSystemTimeLow();
    if (s_lastIterUs) {
        const int d = (int)(now - s_lastIterUs);
        if (d > 0) s_timeMs += (unsigned int)d / 1000u;
    }
    s_lastIterUs = now;
    s_nowUs = now;
}

void diagInit(void) {
    if (s_armed || s_failed) return;

    // Only ever armed by the CI harness: data/autotest.txt has to sit next to
    // the EBOOT. A normal player session never has one, so it never pays for
    // (or writes) a diag file.
    FILE* probe = fopen(assetPath("data/autotest.txt"), "rb");
    if (!probe) probe = fopen("data/autotest.txt", "rb");
    if (!probe) { s_failed = 1; return; }
    fclose(probe);

    s_fp = fopen(savePath("diag.txt"), "w");
    if (!s_fp) { s_failed = 1; return; }
    s_armed = 1;

    s_lastIterUs   = sceKernelGetSystemTimeLow();
    s_nowUs        = s_lastIterUs;
    s_lastSampleUs = s_lastIterUs;

    fputs("# MCPSP diag v1 -- tab-free key=value rows, parsed by tools/report.py\n"
          "# t=<wall s> frame=<monotonic main-loop iters> state=<screen[/overlay]>\n"
          "# heap=<malloc uordblks> arena=<malloc arena> peak=<max heap seen>\n"
          "# world/block/data/light=<world store bytes>\n"
          "# sysfree=<sceKernelTotalFreeMemSize now, KB> sysmin=<low-water, KB>\n"
          "# ents=<level entities> entcap=<entity cap drops> gs=<in-game seconds>\n"
          "#   frozen=<0|1> fps=<iters/s>\n"
          "# stalls=<iterations over 2s>\n"
          "# event=state|tick|stall|clean_exit\n", s_fp);

    // Boot row: the memory tier decides which graphics features are silently
    // forced off (low-memory forces smooth lighting off, which disables AO), so
    // record it once up front. Without this a flat-looking build is ambiguous:
    // bug or low-memory tier?
    fprintf(s_fp, "# boot lowmem_psp=%d lowmem_heap=%d smooth=%d\n",
            g_lowMemPsp ? 1 : 0, g_lowMemHeap ? 1 : 0,
            g_smoothLighting ? 1 : 0);
    fflush(s_fp);
}

bool diagActive(void) { return s_fp != 0; }

static void emit(int code, const char* ev) {
    if (!s_fp) return;

    struct mallinfo mi = mallinfo();
    const unsigned int heap  = (unsigned int)mi.uordblks;
    const unsigned int arena = (unsigned int)mi.arena;
    if (heap > s_peakHeap) s_peakHeap = heap;

    const unsigned int sysFreeK =
        (unsigned int)(sceKernelTotalFreeMemSize() / 1024u);
    if (!s_minSysFreeK || sysFreeK < s_minSysFreeK) s_minSysFreeK = sysFreeK;

    unsigned int wb = 0, bb = 0, db = 0, lb = 0;
    if (g_worldBuilt) {
        wb = worldMemBytes(&g_world);
        bb = blockBytes(&g_world);
        db = worldDataBytes(&g_world);
        lb = lightBytes(&g_world);
    }

    float fps = 0.0f;
    if (s_nowUs > s_lastSampleUs && s_ivFrames) {
        fps = (s_ivFrames * 1000000.0f) / (float)(s_nowUs - s_lastSampleUs);
    }

    // Sized to the worst case, not to the observed one. Every value below is
    // 10 digits, the state name is at most "game.options" (12) and an event
    // name is caller-supplied, so with the `entcap=` field added the
    // theoretical maximum is ~337 bytes. The old 320 would have truncated a
    // long mark name and cut the trailing `event=` field, which is exactly the
    // field report.py keys on (tick vs state vs script_end). 384 costs 64 bytes
    // of stack in a function that runs once per 30 s and on screen changes.
    char line[384];
    int n = snprintf(line, sizeof(line),
                     "t=%u frame=%u state=%s heap=%u arena=%u peak=%u "
                     "world=%u block=%u data=%u light=%u "
                     "sysfree=%u sysmin=%u ents=%u entcap=%u gs=%d frozen=%d fps=%d "
                     "oom=%u stall=%u event=%s\n",
                     s_timeMs / 1000u, s_frames, stateName(code),
                     heap, arena, s_peakHeap,
                     wb, bb, db, lb,
                     sysFreeK, s_minSysFreeK,
                     (int)g_level.entities.size(),
                     (unsigned)g_entityCapDrops,
                     (int)g_gameSeconds, g_gameFrozen ? 1 : 0,
                     (int)(fps + 0.5f),
                     (unsigned)g_blockOomDrops, s_stalls,
                     ev);
    if (n > 0) {
        if (n > (int)sizeof(line) - 1) n = (int)sizeof(line) - 1;
        fwrite(line, 1, (size_t)n, s_fp);
        fflush(s_fp);
    }

    s_ivFrames = 0;
    s_lastSampleUs = s_nowUs;
    s_haveSample = true;
}

void diagFrame(int screenId) {
    if (!s_fp) {
        if (!s_armed && !s_failed) diagInit();
        if (!s_fp) return;
    }

    const unsigned int prevIterUs = s_nowUs;
    s_frames++;
    s_ivFrames++;
    clockAdvance();

    // One main-loop iteration over 2s is a hitch worth recording; a run of them
    // is what a soft hang looks like before the watchdog fires. Skip the very
    // first iteration: it inherits the Mojang splash's runtime, not a stall.
    if (!s_firstIter && prevIterUs && (int)(s_nowUs - prevIterUs) > 2000000) {
        s_stalls++;
        if (s_stalls <= 32) emit(stateCode(screenId), "stall");
    }

    if ((s_frames % DIAG_PEAK_EVERY) == 0) {
        struct mallinfo mi = mallinfo();
        const unsigned int h = (unsigned int)mi.uordblks;
        if (h > s_peakHeap) s_peakHeap = h;
    }

    s_firstIter = false;

    const int code = stateCode(screenId);

    if (!s_haveSample || code != s_lastState) {
        // Sample the moment the screen changes. This is what makes the log a
        // state timeline, and what tells a legitimately static menu apart from
        // a hung frame: state changes, frame still climbs.
        s_lastState = code;
        emit(code, "state");
        return;
    }

    if (s_nowUs - s_lastSampleUs >= DIAG_INTERVAL_US) emit(code, "tick");
}

void diagEvent(const char* name) {
    if (!s_fp) return;
    clockAdvance();
    emit(s_lastState < 0 ? 16 : s_lastState, name ? name : "event");
}

void diagShutdown(const char* reason) {
    if (!s_fp) return;
    clockAdvance();
    emit(s_lastState < 0 ? 16 : s_lastState, reason ? reason : "shutdown");
    fclose(s_fp);
    s_fp = 0;
}

#endif
