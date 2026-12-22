// Host proof for v2.0-java core engine upgrades:
//  1. Proximity + Depth Band Cave Culling (no block-break reloads, nearby caves always visible)
//  2. Look-Ahead Forward Streaming + Smart Eviction Hysteresis
//  3. Sprinting (double-tap, auto-sprint, hunger/sneak/wall guards) & Dynamic FOV
//  4. Dynamic Weather State & Color Blending
//  5. Java 1.7.10 XP Curve, Ore XP, Enchantment Packing, Rolling & Tooltip Formatting

#include "client/renderer/level/stream_cull.h"
#include "world/entity/sprint_math.h"
#include "world/level/weather.h"
#include "world/item/enchant.h"
#include <cstdio>
#include <cstring>
#include <cmath>

static int g_pass = 0, g_fail = 0;

static void check(bool ok, const char* msg) {
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        std::printf("  FAIL: %s\n", msg);
    }
}

static void testCaveProximityCulling() {
    // 1. Within 48m proximity bubble: ALWAYS visible even deeply underground while player is on surface
    check(sectionCaveProximityVisible(0.0f, 0, 16, 70, 72.0f, 70, 15),
          "sec 0 directly under player is visible");
    check(sectionCaveProximityVisible(47.5f * 47.5f, 1, 16, 72, 74.0f, 72, 15),
          "deep cave section at 47.5m is visible while on surface");

    // 2. Beyond 48m while player is on bright surface: deeply buried section is culled
    check(!sectionCaveProximityVisible(64.0f * 64.0f, 1, 16, 70, 72.0f, 70, 15),
          "deep buried section (top=32 vs surface 70) at 64m culled on surface");
    // Surface-adjacent section beyond 48m remains visible (top=64 >= 70-14=56)
    check(sectionCaveProximityVisible(64.0f * 64.0f, 3, 16, 70, 72.0f, 70, 15),
          "surface-band section (top=64 vs surface 70) at 64m stays visible");

    // 3. When player enters a cave (depth below surface or low skylight), ALL distant cave sections visible
    check(sectionCaveProximityVisible(80.0f * 80.0f, 1, 16, 70, 40.0f, 70, 15),
          "player underground sees distant cave sections");
    check(sectionCaveProximityVisible(80.0f * 80.0f, 1, 16, 70, 70.0f, 70, 4),
          "player under low skylight sees distant cave sections");

    // 4. Determinism: repeated checks without graph state never flip on block edits
    bool a = sectionCaveProximityVisible(30.0f * 30.0f, 2, 16, 68, 70.0f, 68, 15);
    bool b = sectionCaveProximityVisible(30.0f * 30.0f, 2, 16, 68, 70.0f, 68, 15);
    check(a && b, "proximity cave visibility is deterministic");

    // 5. Hybrid Smart Cave Culling: 6-face neighbor seal + 24m safety bubble + exact depth band
    unsigned char allOpaque[6] = { 0x3Fu, 0x3Fu, 0x3Fu, 0x3Fu, 0x3Fu, 0x3Fu };
    check(sectionAllSixNeighborsSealed(1, allOpaque),
          "section surrounded by 6 opaque neighbors is provably sealed");
    unsigned char bedrockFloor[6] = { 0x3Fu, 0x3Fu, 0x00u, 0x3Fu, 0x3Fu, 0x3Fu };
    check(sectionAllSixNeighborsSealed(0, bedrockFloor),
          "section 0 above bedrock seals bottom face automatically");
    // Breaking 1 block on neighbor above clears F_DOWN (bit 2) of top neighbor -> immediately unseals!
    unsigned char brokenCeiling[6] = { 0x3Fu, 0x3Fu, 0x3Fu, (unsigned char)(0x3Fu & ~(1u << 2)), 0x3Fu, 0x3Fu };
    check(!sectionAllSixNeighborsSealed(1, brokenCeiling),
          "breaking a block on neighbor ceiling immediately unseals section below");

    // Camera's own section is NEVER culled even if surrounded by 6 opaque walls
    check(sectionCaveSmartVisible(0.0f, 1, 16, 70, 20.0f, 70, 0, false, true, true),
          "camera section never culls even if neighbors are sealed");
    // Sealed underground section culls even at close range when camera is outside it
    check(!sectionCaveSmartVisible(16.0f * 16.0f, 1, 16, 70, 72.0f, 70, 15, false, true, false),
          "sealed buried section culls cleanly");
    // Non-sealed section within 24m safety bubble ALWAYS stays visible (breaking/placing blocks never derenders behind)
    check(sectionCaveSmartVisible(10.0f * 10.0f, 1, 16, 70, 72.0f, 70, 15, false, false, false),
          "unsealed section within 24m safety bubble always visible");
    // At 32m (inside Short 48m view distance!), dark buried section below nbrMinSurfY-8 is culled on surface
    check(!sectionCaveSmartVisible(32.0f * 32.0f, 1, 16, 70, 72.0f, 70, 15, false, false, false),
          "buried dark cave at 32m (within Short 48m) culled on surface");
    // Skylit ravine/cave mouth at 32m stays visible
    check(sectionCaveSmartVisible(32.0f * 32.0f, 1, 16, 70, 72.0f, 70, 15, true, false, false),
          "skylit cave mouth/ravine at 32m stays visible");
    // Underground player sees unsealed distant caves, while sealed pockets still cull
    check(sectionCaveSmartVisible(40.0f * 40.0f, 1, 16, 70, 24.0f, 70, 0, false, false, false),
          "underground player sees unsealed distant caves");
    check(!sectionCaveSmartVisible(40.0f * 40.0f, 1, 16, 70, 24.0f, 70, 0, false, true, false),
          "underground player still culls 6-face sealed stone pockets");
}

static void testLookAheadStreaming() {
    // Inside safety ring (innerRingD2 = 4.0 chunks^2): isotropic
    float fwdInner  = streamForwardScore( 1.5f, 0.0f, 1.0f, 0.0f, 4.0f);
    float rearInner = streamForwardScore(-1.5f, 0.0f, 1.0f, 0.0f, 4.0f);
    check(std::fabs(fwdInner - rearInner) < 1e-4f, "safety ring is isotropic");

    // Outside safety ring: forward chunk scores ~2.5x lower (higher priority) than side/rear
    float fwdOuter  = streamForwardScore( 5.0f, 0.0f, 1.0f, 0.0f, 4.0f);
    float sideOuter = streamForwardScore( 0.0f, 5.0f, 1.0f, 0.0f, 4.0f);
    float rearOuter = streamForwardScore(-5.0f, 0.0f, 1.0f, 0.0f, 4.0f);
    check(fwdOuter < sideOuter && sideOuter < rearOuter,
          "forward < side < rear priority ordering");
    check(fwdOuter <= 0.41f * 25.0f, "forward cone gets 2.5x priority boost (0.40x score)");
    check(rearOuter >= 1.45f * 25.0f, "rear chunks deprioritized");

    // Smart hysteresis eviction radius: R+3 clamped safely below slotSide/2
    check(streamEvictRadius(4, 16) == 7, "Short R=4 on 16x16 slots -> E=7 (safe < 8)");
    check(streamEvictRadius(5, 18) == 8, "Normal R=5 on 18x18 slots -> E=8 (safe < 9)");
    check(streamEvictRadius(8, 22) == 10, "Extreme R=8 on 22x22 slots -> E=10 (safe < 11)");
}

static void testSprintAndDynamicFov() {
    SprintInputState st;
    bool sp = false;
    // 1. Single tap forward does not sprint when autoSprint=false
    sp = sprintUpdateTick(st, sp, 0.95f, false, false, false, false, false, 20, false, false);
    check(!sp, "single forward push does not sprint without autoSprint");
    // Release within tap window
    sp = sprintUpdateTick(st, sp, 0.0f, false, false, false, false, false, 20, false, false);
    check(!sp && st.armed && st.tapWindowTicks == 8, "release arms double-tap window");
    // Second forward push within window activates sprint
    sp = sprintUpdateTick(st, sp, 0.90f, false, false, false, false, false, 20, false, false);
    check(sp, "double-tap forward activates sprint");
    // Hunger <= 6 cancels sprint in Survival
    bool spHungry = sprintUpdateTick(st, true, 0.90f, false, false, false, false, false, 6, false, false);
    check(!spHungry, "hunger <= 6 stops sprint in Survival");
    // Creative ignores hunger <= 6
    bool spCreat = sprintUpdateTick(st, true, 0.90f, false, false, false, false, false, 2, true, false);
    check(spCreat, "Creative keeps sprint regardless of hunger");
    // Horizontal wall collision stops sprint
    bool spWall = sprintUpdateTick(st, true, 0.90f, false, false, false, false, true, 20, false, false);
    check(!spWall, "wall collision cancels sprint");
    // Sneaking stops sprint
    bool spSneak = sprintUpdateTick(st, true, 0.90f, true, false, false, false, false, 20, false, false);
    check(!spSneak, "sneaking cancels sprint");
    // Auto-sprint triggers on full stick push >= 0.90
    SprintInputState stAuto;
    bool spAuto = sprintUpdateTick(stAuto, false, 0.95f, false, false, false, false, false, 20, false, true);
    check(spAuto, "autoSprint activates on full stick push");

    // Dynamic FOV smooth interpolation
    float fov = 70.0f;
    for (int i = 0; i < 40; i++) fov = dynamicFovStep(fov, false, true, false, false);
    check(std::fabs(fov - 78.5f) < 0.1f, "Dynamic FOV converges to 78.5 while sprinting");
    for (int i = 0; i < 40; i++) fov = dynamicFovStep(fov, true, false, false, false);
    check(std::fabs(fov - 60.0f) < 0.1f, "Dynamic FOV converges to 60.0 underwater");
    for (int i = 0; i < 40; i++) fov = dynamicFovStep(fov, false, false, false, true);
    check(std::fabs(fov - 64.0f) < 0.1f, "Dynamic FOV converges to 64.0 while drawing bow");
    for (int i = 0; i < 40; i++) fov = dynamicFovStep(fov, false, false, false, false);
    check(std::fabs(fov - 70.0f) < 0.1f, "Dynamic FOV returns to 70.0 walking");
}

static void testWeather() {
    WeatherState w;
    weatherReset(w, 42u);
    check(!w.raining && w.rainLevel == 0.0f && w.rainTime >= 6000, "weatherReset starts clear");
    weatherToggle(w, 100u);
    check(w.raining && w.rainTime >= 2400, "weatherToggle starts rainstorm");
    for (int i = 0; i < 120; i++) weatherTick(w, (unsigned int)i);
    check(std::fabs(w.rainLevel - 1.0f) < 1e-4f, "rainLevel smoothly ramps to 1.0");
    weatherToggle(w, 200u);
    check(!w.raining, "weatherToggle clears storm");
    for (int i = 0; i < 120; i++) weatherTick(w, (unsigned int)i);
    check(w.rainLevel == 0.0f, "rainLevel smoothly ramps back to 0.0");

    unsigned int mid = weatherBlendABGR(0xFF000000u, 0xFF64C8FAu, 0.5f);
    check(((mid & 0xFFu) == 125u) && (((mid >> 8) & 0xFFu) == 100u) && (((mid >> 16) & 0xFFu) == 50u),
          "weatherBlendABGR interpolates ABGR channels cleanly");
}

static void testXpAndEnchanting() {
    // Exact Java 1.7.10 XP bar cap curve
    check(xpBarCapForLevel(0) == 17,  "Java 1.7.10 lvl 0 cap == 17");
    check(xpBarCapForLevel(14) == 17, "Java 1.7.10 lvl 14 cap == 17");
    check(xpBarCapForLevel(15) == 17, "Java 1.7.10 lvl 15 cap == 17");
    check(xpBarCapForLevel(16) == 20, "Java 1.7.10 lvl 16 cap == 20");
    check(xpBarCapForLevel(29) == 59, "Java 1.7.10 lvl 29 cap == 59");
    check(xpBarCapForLevel(30) == 62, "Java 1.7.10 lvl 30 cap == 62");
    check(xpBarCapForLevel(31) == 69, "Java 1.7.10 lvl 31 cap == 69");

    // Multi-level XP gain & 5-level milestone trigger
    int lvl = 0, total = 0;
    float prog = 0.0f;
    bool m1 = xpAddAmount(lvl, prog, total, 17 * 4);
    check(lvl == 4 && !m1 && total == 68, "4 levels gained without 5-level milestone");
    bool m2 = xpAddAmount(lvl, prog, total, 17);
    check(lvl == 5 && m2 && total == 85, "level 5 crosses milestone fanfare");

    // Ore XP
    check(xpForMinedOre(16, 0) >= 1 && xpForMinedOre(16, 1) <= 2, "coal ore XP 1..2");
    check(xpForMinedOre(56, 0) >= 4 && xpForMinedOre(56, 3) <= 7, "diamond ore XP 4..7");
    check(xpForMinedOre(1, 0) == 0, "stone yields 0 XP");

    // Enchantment packing, retrieval & formatting
    unsigned short e = enchPack(ENCH_SHARPNESS, 4, ENCH_UNBREAKING, 3);
    check(enchGetLevel(e, ENCH_SHARPNESS) == 4 && enchGetLevel(e, ENCH_UNBREAKING) == 3 &&
          enchGetLevel(e, ENCH_FORTUNE) == 0, "enchPack & enchGetLevel roundtrip");
    char tip[64];
    enchFormatTooltip(e, tip, (int)sizeof(tip));
    check(std::strcmp(tip, "Sharpness IV, Unbreaking III") == 0, "enchFormatTooltip dual enchant");

    // Enchantment rolling across gear categories & bookshelf scaling
    int cLow = 0, cHigh = 0;
    unsigned short eLow = 0, eHigh = 0;
    check(enchRollOption(276, 0, 0, 12345u, &cLow, &eLow), "diamond sword rolls tier 0");
    check(enchRollOption(276, 2, 15, 12345u, &cHigh, &eHigh), "diamond sword rolls tier 2 with 15 books");
    check(cHigh > cLow && cHigh == 30, "15 bookshelves reach level 30 tier 2 cost");
    check(enchGetLevel(eLow, ENCH_SHARPNESS) > 0 || enchGetLevel(eLow, ENCH_KNOCKBACK) > 0 ||
          enchGetLevel(eLow, ENCH_UNBREAKING) > 0, "sword receives valid sword enchantment");
    check(enchRollOption(278, 2, 15, 777u, &cHigh, &eHigh), "diamond pickaxe rolls enchant");
    check(enchRollOption(261, 2, 15, 888u, &cHigh, &eHigh), "bow rolls enchant");
    check(enchRollOption(313, 2, 15, 999u, &cHigh, &eHigh), "diamond boots roll enchant");
    check(!enchRollOption(1, 0, 0, 123u, &cLow, &eLow), "stone block cannot be enchanted");
}

int main() {
    testCaveProximityCulling();
    testLookAheadStreaming();
    testSprintAndDynamicFov();
    testWeather();
    testXpAndEnchanting();
    std::printf("v2_polish_test: %d passed, %d failed\n", g_pass, g_fail);
    std::printf("RESULT: %s\n", g_fail == 0 ? "PASS" : "FAIL");
    return g_fail == 0 ? 0 : 1;
}
