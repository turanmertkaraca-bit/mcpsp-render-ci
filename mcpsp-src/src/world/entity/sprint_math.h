#ifndef MCPSP_SPRINT_MATH_H
#define MCPSP_SPRINT_MATH_H

struct SprintInputState {
    int  tapWindowTicks;   // countdown ticks after a forward release (max 8 ticks = 0.4s)
    bool prevFwdHigh;      // true if moveV was >= 0.65 on previous tick
    bool armed;            // true after first tap + release, ready for 2nd tap

    SprintInputState() : tapWindowTicks(0), prevFwdHigh(false), armed(false) {}
};

// Pure Java 1.7.10 sprint state update:
//  - Classic double-tap forward (push >= 0.65, release <= 0.35, push >= 0.65 within 8 ticks)
//  - Optional autoSprint (full stick push >= 0.90)
//  - Respects hunger > 6 (unless creative), sneak, item use, mount, water, horizontal wall hit
static inline bool sprintUpdateTick(
    SprintInputState& st,
    bool currentlySprinting,
    float moveV,
    bool sneaking,
    bool usingItem,
    bool onMount,
    bool inWater,
    bool horizCollision,
    int foodLevel,
    bool isCreative,
    bool autoSprint)
{
    if (st.tapWindowTicks > 0) {
        st.tapWindowTicks--;
        if (st.tapWindowTicks == 0) st.armed = false;
    }

    const bool fwdHigh = (moveV >= 0.65f);
    const bool fwdLow  = (moveV <= 0.35f);
    bool doubleTapped  = false;

    if (fwdHigh && !st.prevFwdHigh) {
        if (st.armed && st.tapWindowTicks > 0) {
            doubleTapped = true;
            st.armed = false;
            st.tapWindowTicks = 0;
        }
    } else if (fwdLow && st.prevFwdHigh) {
        st.armed = true;
        st.tapWindowTicks = 8; // 0.40s window at 20 TPS
    }
    st.prevFwdHigh = fwdHigh;

    const bool canSprint = !sneaking && !usingItem && !onMount && !inWater &&
                           (isCreative || foodLevel > 6);

    bool next = currentlySprinting;
    if (!canSprint || moveV < 0.40f || horizCollision) {
        next = false;
    } else if (doubleTapped || (autoSprint && moveV >= 0.90f)) {
        next = true;
    }
    return next;
}

// Smoothly interpolates camera FOV toward Java 1.7.10 target:
//  60° underwater, 78.5° sprinting, 64° drawing bow, 70° walking.
static inline float dynamicFovStep(
    float currentFov,
    bool underwater,
    bool sprinting,
    bool flyingFast,
    bool drawingBow)
{
    float target = 70.0f;
    if (underwater)       target = 60.0f;
    else if (drawingBow)  target = 64.0f;
    else if (sprinting)   target = 78.5f;
    else if (flyingFast)  target = 74.5f;

    float next = currentFov + (target - currentFov) * 0.16f;
    if (next < 55.0f) next = 55.0f;
    if (next > 85.0f) next = 85.0f;
    return next;
}

#endif
