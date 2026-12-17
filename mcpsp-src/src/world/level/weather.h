#ifndef MCPSP_WORLD_WEATHER_H
#define MCPSP_WORLD_WEATHER_H

struct WeatherState {
    bool  raining;
    int   rainTime;      // ticks remaining in current state
    float rainLevel;     // smoothed 0.0 (clear) .. 1.0 (full storm)
    float prevRainLevel;
    int   soundTimer;

    WeatherState()
        : raining(false), rainTime(7200), rainLevel(0.0f),
          prevRainLevel(0.0f), soundTimer(0) {}
};

static inline void weatherReset(WeatherState& st, unsigned int seed = 1u) {
    st.raining = false;
    st.rainTime = 6000 + (int)(seed % 6000u); // 5-10 min initial clear sky
    st.rainLevel = 0.0f;
    st.prevRainLevel = 0.0f;
    st.soundTimer = 0;
}

static inline void weatherToggle(WeatherState& st, unsigned int rngVal = 0u) {
    st.raining = !st.raining;
    st.rainTime = st.raining
        ? (2400 + (int)(rngVal % 3600u))    // 2-5 min rainstorm
        : (8400 + (int)(rngVal % 9600u));   // 7-15 min clear sky
}

// Pure deterministic 20-TPS weather update.
static inline void weatherTick(WeatherState& st, unsigned int rngVal) {
    st.prevRainLevel = st.rainLevel;
    if (--st.rainTime <= 0) {
        weatherToggle(st, rngVal);
    }
    if (st.raining) {
        st.rainLevel += 0.01f;
        if (st.rainLevel > 1.0f) st.rainLevel = 1.0f;
    } else {
        st.rainLevel -= 0.01f;
        if (st.rainLevel < 0.0f) st.rainLevel = 0.0f;
    }
    if (st.soundTimer > 0) st.soundTimer--;
}

// Blend an ABGR color toward a target ABGR color by t in [0, 1].
static inline unsigned int weatherBlendABGR(unsigned int a, unsigned int b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    unsigned int out = (a & 0xFF000000u);
    for (int ch = 0; ch < 3; ch++) {
        int ca = (int)((a >> (ch * 8)) & 0xFFu);
        int cb = (int)((b >> (ch * 8)) & 0xFFu);
        int cv = ca + (int)((cb - ca) * t + 0.5f);
        if (cv < 0) cv = 0;
        if (cv > 255) cv = 255;
        out |= (unsigned int)cv << (ch * 8);
    }
    return out;
}

extern WeatherState g_weather;

#endif
