#include "platform/audio/sound.h"

#include <pspkernel.h>
#include <pspaudio.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>
#include <malloc.h>

#include "platform/path.h"
#include <pspmp3.h>
#include <psputility.h>

#define SAMPLE_RATE   44100
#define SAMPLE_COUNT   1024
#define MAX_VOICES       16

#define NAME_LEN         24
#define PACK_MAGIC 0x4753434DU
#define MUSIC_MAGIC 0x34554D4DU

struct Entry {
    char         name[NAME_LEN];
    unsigned int offset;
    unsigned int frames;
};

struct Voice {
    const signed char* frames;
    unsigned int frameCount;

    unsigned int frame;
    unsigned int frac;
    unsigned int step;
    int          vol;
    unsigned char cat;
    volatile int playing;
};

static Entry*             g_index;
static int                g_count;
static const signed char* g_pcm;
static unsigned int       g_srcRate = 22050;
static Voice              g_voices[MAX_VOICES];
static int                g_channel = -1;

extern volatile bool      g_guDialogActive;
static float              g_master  = 1.0f;

static float              g_catVol[SND_CAT_COUNT];
static struct CatVolDefaults {
    CatVolDefaults() { for (int i = 0; i < SND_CAT_COUNT; i++) g_catVol[i] = 1.0f; }
} g_catVolDefaults;

static Entry*             g_caveIndex;
static int                g_caveCount;
static unsigned int       g_caveRate;
static unsigned int       g_cavePcmBase;
static unsigned int       g_caveMaxFrames;
static signed char*       g_caveBuf;
static char               g_cavePath[64];

#define MUSIC_HALF_SAMPLES 16384
#define MUSIC_IN_BUF       (16 * 1024)
#define MUSIC_PCM_BUF      (9216)
static Entry*             g_musIndex;
static int                g_musCount;
static unsigned int       g_musRate;
static unsigned int       g_musPcmBase;
static char               g_musPath[64];
static bool*              g_musHeard;
static bool               g_musResource;

static short*             g_musBuf;
static volatile int       g_musReady[2];
static volatile int       g_musPlaying;
static volatile int       g_musEnded;
static int                g_musHalf;
static unsigned int       g_musPos;
static unsigned int       g_musFilled;

static FILE*              g_musFile;
static unsigned int       g_musNextAt;
static int                g_musHandle = -1;
static unsigned char*     g_musInBuf;
static unsigned char*     g_musPcmBuf;
static short*             g_musPcmPtr;
static int                g_musPcmLeft;

#define MUS_FADE 256
static unsigned int       musFade = MUS_FADE;
static int                g_musPrimed = 0;

static int                g_musLastSample = 0;
static int                g_thid    = -1;
static volatile int       g_mixerQuit = 0;

static int                g_musThid = -1;
static volatile int       g_musQuit = 0;

static SceUID             g_musSema = -1;
static inline void musicLock(void)   { if (g_musSema >= 0) sceKernelWaitSema(g_musSema, 1, 0); }
static inline void musicUnlock(void) { if (g_musSema >= 0) sceKernelSignalSema(g_musSema, 1); }

static bool loadPack(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;

    unsigned int header[4];
    if (fread(header, sizeof(header), 1, f) != 1 || header[0] != PACK_MAGIC) {
        fclose(f);
        return false;
    }

    int count = (int)header[1];
    unsigned int pcmBytes = header[2];
    unsigned int rate     = header[3];
    if (count <= 0 || !rate) { fclose(f); return false; }

    Entry* index      = (Entry*)malloc(sizeof(Entry) * count);
    signed char* pcm  = (signed char*)malloc(pcmBytes);
    if (!index || !pcm ||
        fread(index, sizeof(Entry), count, f) != (size_t)count ||
        fread(pcm, 1, pcmBytes, f) != pcmBytes) {
        free(index);
        free(pcm);
        fclose(f);
        return false;
    }
    fclose(f);

    g_index   = index;
    g_count   = count;
    g_pcm     = pcm;
    g_srcRate = rate;
    return true;
}

static int findFirst(const char* name) {
    int lo = 0, hi = g_count - 1, hit = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int cmp = strcmp(g_index[mid].name, name);
        if (cmp < 0)      lo = mid + 1;
        else if (cmp > 0) hi = mid - 1;
        else { hit = mid; hi = mid - 1; }
    }
    return hit;
}

void soundMixBlock(short* out) {
    bool any = g_musPlaying;
    for (int v = 0; v < MAX_VOICES && !any; v++) {
        if (g_voices[v].playing) any = true;
    }
    if (!any) {
        memset(out, 0, SAMPLE_COUNT * 2 * sizeof(short));
        return;
    }

    static int mix[SAMPLE_COUNT];

    memset(mix, 0, sizeof(mix));

    for (int v = 0; v < MAX_VOICES; v++) {
        Voice* s = &g_voices[v];
        if (!s->playing) continue;

        unsigned int frame = s->frame, frac = s->frac;
        for (int i = 0; i < SAMPLE_COUNT; i++) {
            if (frame >= s->frameCount) { s->playing = 0; break; }

            int sample1 = s->frames[frame] << 8;
            int sample2 = (frame + 1 < s->frameCount) ? (s->frames[frame + 1] << 8) : sample1;
            int interp = sample1 + (((sample2 - sample1) * (int)frac) >> 16);

            mix[i] += (interp * s->vol) >> 12;

            frac += s->step;
            frame += frac >> 16;
            frac  &= 0xFFFF;
        }
        s->frame = frame; s->frac = frac;
    }

    if (g_musPlaying) {
        int vol = (int)(g_catVol[SND_CAT_MUSIC] * 4096.0f);
        unsigned int pos = g_musPos, halfN = MUSIC_HALF_SAMPLES;
        int half = g_musHalf;
        int last = g_musLastSample;
        int i = 0;
        for (; i < SAMPLE_COUNT; i++) {
            if (!g_musReady[half]) {
                if (g_musEnded) g_musPlaying = 0;
                break;
            }
            const short* h = g_musBuf + half * halfN;
            int s1 = h[pos];

            last = (s1 * vol) >> 12;

            if (musFade < MUS_FADE) { last = last * (int)musFade / MUS_FADE; musFade++; }
            mix[i] += last;
            if (++pos >= halfN) {
                pos = 0;
                g_musReady[half] = 0;
                half ^= 1;
            }
        }
        g_musPos = pos; g_musHalf = half;
        g_musLastSample = last;
        if (i >= SAMPLE_COUNT) g_musPrimed = 1;

        if (i < SAMPLE_COUNT) {
            g_musPrimed = 0;
            int n = SAMPLE_COUNT - i;
            if (n > MUS_FADE) n = MUS_FADE;
            for (int k = 0; k < n; k++) mix[i + k] += last * (MUS_FADE - k) / MUS_FADE;
            musFade = 0;
            g_musLastSample = 0;

        }
    } else {

        if (g_musLastSample) {
            int n = (MUS_FADE < SAMPLE_COUNT) ? MUS_FADE : SAMPLE_COUNT;
            for (int k = 0; k < n; k++) mix[k] += g_musLastSample * (MUS_FADE - k) / MUS_FADE;
            g_musLastSample = 0;
        }
        musFade = 0;
    }

    for (int i = 0; i < SAMPLE_COUNT; i++) {
        int sample = mix[i];
        if (sample >  32767) sample =  32767;
        if (sample < -32768) sample = -32768;
        out[i * 2] = out[i * 2 + 1] = (short)sample;
    }
}

static int mixerThread(SceSize , void* ) {

    static short __attribute__((aligned(64))) out[2][SAMPLE_COUNT * 2];
    int buf = 0;

    static const int MIX_PRIO_GAME   = 0x1A;
    static const int MIX_PRIO_DIALOG = 0x10;
    bool raisedForDialog = false;

    while (!g_mixerQuit) {
        if (g_guDialogActive != raisedForDialog) {
            raisedForDialog = g_guDialogActive;
            sceKernelChangeThreadPriority(0, raisedForDialog ? MIX_PRIO_DIALOG : MIX_PRIO_GAME);
        }
        soundMixBlock(out[buf]);

        int vol = (int)(g_master * PSP_AUDIO_VOLUME_MAX);
        sceAudioOutputPannedBlocking(g_channel, vol, vol, out[buf]);
        buf ^= 1;
    }
    return 0;
}

static bool loadCaveIndex(const char* path);
static bool loadMusicIndex(const char* path);
static void musicReleaseResource(void);

static int cmpEntryName(const void* a, const void* b) {
    return strcmp(((const Entry*)a)->name, ((const Entry*)b)->name);
}

static void buildFallbackPack(void) {
    struct SynthSpec {
        const char* name;
        int kind;   // 0=click, 1=pop, 2=step, 3=thud, 4=explode, 5=fizz, 6=bow, 7=chime, 8=tone, 9=creak
        float f0, f1;
        int ms;
        float amp;
    };
    static const SynthSpec kSpecs[] = {
        { "ambient.weather.rain",    5, 1150.0f, 820.0f, 520, 0.36f },
        { "damage.fallbig",          3, 130.0f,  42.0f, 190, 0.90f },
        { "damage.hit",              3, 340.0f, 110.0f,  95, 0.85f },
        { "damage.fallsmall",        3, 180.0f,  70.0f, 110, 0.70f },
        { "fire.fire",               5, 900.0f, 500.0f, 220, 0.40f },
        { "fire.ignite",             5, 2800.0f, 900.0f, 95, 0.75f },
        { "liquid.water",            1, 320.0f, 780.0f, 160, 0.50f },
        { "mob.chicken",             8, 860.0f, 620.0f, 160, 0.60f },
        { "mob.chickenhurt",         8, 1180.0f, 700.0f, 140, 0.75f },
        { "mob.cow",                 8, 155.0f, 125.0f, 340, 0.65f },
        { "mob.cowhurt",             8, 210.0f, 140.0f, 220, 0.75f },
        { "mob.creeper",             5, 1600.0f, 600.0f, 260, 0.55f },
        { "mob.creeperdeath",        5, 900.0f, 220.0f, 320, 0.75f },
        { "mob.pig",                 8, 290.0f, 220.0f, 210, 0.65f },
        { "mob.pigdeath",            8, 420.0f, 170.0f, 280, 0.75f },
        { "mob.sheep",               8, 360.0f, 320.0f, 280, 0.60f },
        { "mob.skeleton",            7, 1400.0f, 950.0f, 130, 0.60f },
        { "mob.skeletonhurt",        7, 1750.0f, 750.0f, 140, 0.75f },
        { "mob.spider",              5, 2200.0f, 1100.0f, 150, 0.60f },
        { "mob.spiderdeath",         5, 1600.0f, 450.0f, 240, 0.70f },
        { "mob.zombie",              8, 135.0f,  95.0f, 320, 0.65f },
        { "mob.zombie.wood",         3, 210.0f,  90.0f, 110, 0.75f },
        { "mob.zombie.woodbreak",    4, 300.0f,  55.0f, 240, 0.85f },
        { "mob.zombiedeath",         8, 150.0f,  68.0f, 360, 0.75f },
        { "mob.zombiehurt",          8, 195.0f, 110.0f, 190, 0.75f },
        { "mob.zombiepig.zpig",      8, 165.0f, 120.0f, 280, 0.60f },
        { "mob.zombiepig.zpigangry", 8, 280.0f, 210.0f, 260, 0.75f },
        { "mob.zombiepig.zpigdeath", 8, 220.0f,  85.0f, 320, 0.75f },
        { "mob.zombiepig.zpighurt",  8, 250.0f, 130.0f, 180, 0.75f },
        { "random.bow",              6, 480.0f, 140.0f, 160, 0.75f },
        { "random.bowhit",           7, 720.0f, 260.0f,  95, 0.75f },
        { "random.break",            4, 520.0f, 120.0f, 180, 0.85f },
        { "random.burp",             8, 140.0f,  82.0f, 220, 0.65f },
        { "random.chestclosed",      9, 240.0f, 110.0f, 140, 0.70f },
        { "random.chestopen",        9, 140.0f, 290.0f, 170, 0.70f },
        { "random.click",            0, 1100.0f, 700.0f,  24, 0.65f },
        { "random.door_close",       9, 210.0f,  85.0f, 130, 0.75f },
        { "random.door_open",        9, 130.0f, 250.0f, 150, 0.75f },
        { "random.drink",            1, 280.0f, 520.0f, 120, 0.55f },
        { "random.eat",              2, 520.0f, 260.0f,  90, 0.65f },
        { "random.explode",          4, 180.0f,  32.0f, 460, 0.95f },
        { "random.fizz",             5, 2400.0f, 1200.0f, 190, 0.55f },
        { "random.fuse",             5, 900.0f, 2100.0f, 340, 0.60f },
        { "random.glass",            7, 2600.0f, 1450.0f, 160, 0.75f },
        { "random.hurt",             3, 300.0f,  95.0f, 110, 0.85f },
        { "random.levelup",          7, 880.0f, 1760.0f, 340, 0.75f },
        { "random.orb",              7, 1520.0f, 2180.0f, 95, 0.65f },
        { "random.pop",              1, 360.0f, 920.0f,  65, 0.65f },
        { "random.pop2",             1, 420.0f, 1080.0f, 65, 0.65f },
        { "random.splash",           5, 780.0f, 260.0f, 240, 0.65f },
        { "step.cloth",              2, 340.0f, 180.0f,  65, 0.45f },
        { "step.grass",              2, 480.0f, 220.0f,  70, 0.55f },
        { "step.gravel",             2, 740.0f, 320.0f,  85, 0.65f },
        { "step.sand",               2, 920.0f, 480.0f,  75, 0.50f },
        { "step.stone",              2, 300.0f, 130.0f,  75, 0.65f },
        { "step.wood",               2, 390.0f, 175.0f,  75, 0.65f },
    };
    const int n = (int)(sizeof(kSpecs) / sizeof(kSpecs[0]));
    const unsigned int rate = 22050u;
    unsigned int totalFrames = 0;
    for (int i = 0; i < n; i++) totalFrames += (unsigned int)((kSpecs[i].ms * (int)rate) / 1000);

    Entry* index = (Entry*)calloc((size_t)n, sizeof(Entry));
    signed char* pcm = (signed char*)malloc(totalFrames);
    if (!index || !pcm) {
        free(index);
        free(pcm);
        return;
    }

    unsigned int off = 0;
    unsigned int rng = 0x12345678u;
    auto nextNoise = [&]() -> float {
        rng = rng * 1664525u + 1013904223u;
        return ((float)((int)(rng >> 16) & 0xFFFF) / 32768.0f) - 1.0f;
    };

    for (int i = 0; i < n; i++) {
        const SynthSpec& sp = kSpecs[i];
        unsigned int frames = (unsigned int)((sp.ms * (int)rate) / 1000);
        memset(index[i].name, 0, NAME_LEN);
        strncpy(index[i].name, sp.name, NAME_LEN - 1);
        index[i].offset = off;
        index[i].frames = frames;

        float phase = 0.0f;
        float lp = 0.0f;
        for (unsigned int f = 0; f < frames; f++) {
            float t = (float)f / (float)frames;
            float env = 1.0f - t;
            if (sp.kind == 0 || sp.kind == 2 || sp.kind == 3) env = env * env;
            else if (sp.kind == 1) env = sinf(t * 3.1415926f);
            else env = env * (0.4f + 0.6f * (1.0f - t));
            if (f < 32) env *= (float)f / 32.0f;

            float freq = sp.f0 + (sp.f1 - sp.f0) * t;
            phase += (2.0f * 3.1415926f * freq) / (float)rate;
            float n0 = nextNoise();
            lp = lp * 0.72f + n0 * 0.28f;

            float s = 0.0f;
            switch (sp.kind) {
                case 0: s = sinf(phase) * 0.7f + lp * 0.4f; break;
                case 1: s = sinf(phase) * 0.85f + n0 * 0.10f; break;
                case 2: s = lp * 0.75f + sinf(phase) * 0.35f; break;
                case 3: s = sinf(phase) * 0.75f + lp * 0.5f; break;
                case 4: s = lp * 0.8f + n0 * 0.35f + sinf(phase) * 0.3f; break;
                case 5: s = n0 * 0.65f + lp * 0.35f; break;
                case 6: s = sinf(phase) * 0.55f + n0 * 0.45f; break;
                case 7: s = (sinf(phase) + 0.5f * sinf(phase * 1.41f)) * 0.55f + n0 * 0.25f; break;
                case 8: {
                    float tri = sinf(phase) + 0.35f * sinf(phase * 2.0f);
                    s = tri * 0.65f + lp * 0.15f;
                    break;
                }
                case 9: default:
                    s = (sinf(phase) + 0.4f * sinf(phase * 2.7f)) * 0.55f + lp * 0.35f;
                    break;
            }
            int v = (int)(s * env * sp.amp * 115.0f);
            if (v > 127) v = 127;
            if (v < -128) v = -128;
            pcm[off + f] = (signed char)v;
        }
        off += frames;
    }

    qsort(index, (size_t)n, sizeof(Entry), cmpEntryName);
    g_index   = index;
    g_count   = n;
    g_pcm     = pcm;
    g_srcRate = rate;
}

static int  musicThread(SceSize, void*);

void soundInit(void) {

    srand((unsigned)time(0) * 2654435761u + sceKernelGetSystemTimeLow());

    extern int g_lowMemPsp;
    const char* want  = g_lowMemPsp ? "data/sound/sounds_lo.bin" : "data/sound/sounds.bin";
    const char* other = g_lowMemPsp ? "data/sound/sounds.bin"    : "data/sound/sounds_lo.bin";
    if (!loadPack(assetPath(want))  && !loadPack(want) &&
        !loadPack(assetPath(other)) && !loadPack(other)) {
        buildFallbackPack();
        if (!g_count) return;
    }

    if (!loadCaveIndex(assetPath("data/sound/caves.bin")))
        loadCaveIndex("data/sound/caves.bin");

    if (!loadMusicIndex(assetPath("data/sound/music.bin")))
        loadMusicIndex("data/sound/music.bin");

    g_channel = sceAudioChReserve(0, SAMPLE_COUNT, PSP_AUDIO_FORMAT_STEREO);
    if (g_channel < 0)
        g_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, SAMPLE_COUNT, PSP_AUDIO_FORMAT_STEREO);
    if (g_channel < 0) return;

    g_mixerQuit = 0;
    g_thid = sceKernelCreateThread("sound_thread", mixerThread, 0x1A, 0x10000,
                                   PSP_THREAD_ATTR_USER, 0);
    if (g_thid < 0) return;
    sceKernelStartThread(g_thid, 0, 0);

    g_musSema = sceKernelCreateSema("music_lock", 0, 1, 1, 0);
    g_musQuit = 0;
    g_musThid = sceKernelCreateThread("music_thread", musicThread, 0x21, 0x8000,
                                      PSP_THREAD_ATTR_USER, 0);
    if (g_musThid >= 0) sceKernelStartThread(g_musThid, 0, 0);
}

void soundShutdown(void) {

    if (g_musThid >= 0) {
        g_musQuit = 1;
        SceUInt musTimeout = 1000 * 1000;
        sceKernelWaitThreadEnd(g_musThid, &musTimeout);
        sceKernelDeleteThread(g_musThid);
        g_musThid = -1;
    }
    if (g_musSema >= 0) { sceKernelDeleteSema(g_musSema); g_musSema = -1; }

    if (g_thid >= 0) {
        g_mixerQuit = 1;

        SceUInt timeout = 1000 * 1000;
        sceKernelWaitThreadEnd(g_thid, &timeout);
        sceKernelDeleteThread(g_thid);
        g_thid = -1;
    }
    if (g_channel >= 0) { sceAudioChRelease(g_channel); g_channel = -1; }
    free((void*)g_pcm);  g_pcm = 0;
    free(g_index);       g_index = 0;
    g_count = 0;
    free(g_caveBuf);     g_caveBuf = 0;
    free(g_caveIndex);   g_caveIndex = 0;
    g_caveCount = 0;
    soundMusicStop();
    musicReleaseResource();
    free(g_musBuf);      g_musBuf = 0;
    free(g_musInBuf);    g_musInBuf = 0;
    free(g_musPcmBuf);   g_musPcmBuf = 0;
    free(g_musIndex);    g_musIndex = 0;
    free(g_musHeard);    g_musHeard = 0;
    g_musCount = 0;
}

void soundSetVolume(float volume) {
    g_master = volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume);
}

void soundSetCategoryVolume(int cat, float volume) {
    if (cat < 0 || cat >= SND_CAT_COUNT) return;
    g_catVol[cat] = volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume);

    if (cat == SND_CAT_MUSIC && g_catVol[cat] <= 0.0f) {
        musicLock();
        g_musPlaying = 0;
        g_musReady[0] = 0; g_musReady[1] = 0;
        musicReleaseResource();
        musicUnlock();
    }
}

float soundAttenuate(float distSq, float volume) {

    float dd = 16.0f;
    if (volume > 1.0f) dd *= volume;
    if (distSq >= dd * dd) return 0.0f;

    float mult = 1.1f - sqrtf(distSq) / 20.0f;
    if (mult < -1.0f) mult = -1.0f; else if (mult > 1.0f) mult = 1.0f;
    float v = volume * mult;
    if (v <= 0.0f) return 0.0f;
    return v > 1.0f ? 1.0f : v;
}

static bool loadCaveIndex(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;

    unsigned int header[4];
    if (fread(header, sizeof(header), 1, f) != 1 || header[0] != PACK_MAGIC || !header[1] || !header[3]) {
        fclose(f);
        return false;
    }
    int count = (int)header[1];
    Entry* index = (Entry*)malloc(sizeof(Entry) * count);
    if (!index || fread(index, sizeof(Entry), count, f) != (size_t)count) {
        free(index);
        fclose(f);
        return false;
    }
    fclose(f);

    g_caveMaxFrames = 0;
    for (int i = 0; i < count; i++)
        if (index[i].frames > g_caveMaxFrames) g_caveMaxFrames = index[i].frames;

    g_caveIndex   = index;
    g_caveCount   = count;
    g_caveRate    = header[3];
    g_cavePcmBase = sizeof(header) + sizeof(Entry) * count;
    snprintf(g_cavePath, sizeof(g_cavePath), "%s", path);
    return true;
}

static void playCave(float volume, float pitch) {
    if (!g_caveCount) return;

    for (int v = 0; v < MAX_VOICES; v++)
        if (g_voices[v].playing && g_voices[v].frames == g_caveBuf && g_caveBuf) return;

    Voice* s = 0;
    for (int v = 0; v < MAX_VOICES; v++)
        if (!g_voices[v].playing) { s = &g_voices[v]; break; }
    if (!s) return;

    if (!g_caveBuf) {
        g_caveBuf = (signed char*)malloc(g_caveMaxFrames);
        if (!g_caveBuf) return;
    }

    const Entry* e = &g_caveIndex[rand() % g_caveCount];
    FILE* f = fopen(g_cavePath, "rb");
    if (!f) return;
    bool ok = fseek(f, (long)(g_cavePcmBase + e->offset), SEEK_SET) == 0 &&
              fread(g_caveBuf, 1, e->frames, f) == e->frames;
    fclose(f);
    if (!ok) return;

    s->frames     = g_caveBuf;
    s->frameCount = e->frames;
    s->frame      = 0;
    s->frac       = 0;
    s->step       = (unsigned int)(((float)g_caveRate / SAMPLE_RATE) * pitch * 65536.0f);
    s->vol        = (int)(volume * 4096.0f);
    s->playing    = 1;
}

static bool loadMusicIndex(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;

    unsigned int header[4];
    if (fread(header, sizeof(header), 1, f) != 1 || header[0] != MUSIC_MAGIC ||
        !header[1] || header[3] != SAMPLE_RATE) {
        fclose(f);
        return false;
    }
    int count = (int)header[1];
    Entry* index = (Entry*)malloc(sizeof(Entry) * count);
    bool*  heard = (bool*)calloc(count, sizeof(bool));
    if (!index || !heard || fread(index, sizeof(Entry), count, f) != (size_t)count) {
        free(index);
        free(heard);
        fclose(f);
        return false;
    }
    fclose(f);

    g_musIndex   = index;
    g_musHeard   = heard;
    g_musCount   = count;
    g_musRate    = header[3];
    g_musPcmBase = sizeof(header) + sizeof(Entry) * count;
    snprintf(g_musPath, sizeof(g_musPath), "%s", path);
    return true;
}

static int g_musLast = -1;

const char* soundMusicCurrentTrack(void) {
    if (!g_musPlaying || !g_musIndex || g_musLast < 0 || g_musLast >= g_musCount) return 0;
    return g_musIndex[g_musLast].name;
}

static int musicPickTrack(void) {
    int unheard = 0;
    for (int i = 0; i < g_musCount; i++) if (!g_musHeard[i]) unheard++;
    if (unheard == 0) {
        for (int i = 0; i < g_musCount; i++) g_musHeard[i] = false;
        unheard = g_musCount;
    }

    const bool skipLast = (g_musCount > 1 && g_musLast >= 0 && !g_musHeard[g_musLast]);
    int avail = unheard - (skipLast ? 1 : 0);
    int k = rand() % avail;
    for (int i = 0; i < g_musCount; i++) {
        if (g_musHeard[i]) continue;
        if (skipLast && i == g_musLast) continue;
        if (k-- == 0) { g_musHeard[i] = true; g_musLast = i; return i; }
    }
    return 0;
}

static unsigned int g_musFeedLo, g_musFeedHi;

static unsigned int g_musSamplesLeft = 0xFFFFFFFFu;

enum { MUS_END_DECODER = 0,
       MUS_END_CAP     = 1 };
static unsigned char g_musEndReason;

unsigned int g_musLoopStops;
unsigned int g_musCutShort;
unsigned int g_musCutLeftMs;

static unsigned int musicSampleCap(unsigned int bytes) {
    unsigned long long n = (unsigned long long)bytes * SAMPLE_RATE / 16000ULL;
    n += 4 * 1152;
    return (unsigned int)(n > 0xFFFFFFFFULL ? 0xFFFFFFFFULL : n);
}

static void musicFeed(void) {
    while (sceMp3CheckStreamDataNeeded(g_musHandle) > 0) {
        unsigned char* dst = 0;
        SceInt32 towrite = 0, srcpos = 0;
        if (sceMp3GetInfoToAddStreamData(g_musHandle, &dst, &towrite, &srcpos) < 0) return;
        if (towrite <= 0) return;

        unsigned int pos = (unsigned int)srcpos;
        if (pos < g_musFeedLo || pos >= g_musFeedHi) {
            sceMp3NotifyAddStreamData(g_musHandle, 0);
            return;
        }
        unsigned int left = g_musFeedHi - pos;
        if ((unsigned int)towrite > left) towrite = (SceInt32)left;

        if (fseek(g_musFile, (long)pos, SEEK_SET) != 0) return;
        int got = (int)fread(dst, 1, towrite, g_musFile);

        sceMp3NotifyAddStreamData(g_musHandle, got > 0 ? got : 0);
        if (got <= 0) return;
    }
}

#define MUSIC_CHUNKS_PER_CALL 4
static int          g_musFillHalf = -1;
static unsigned int g_musFillPos  = 0;

static bool musicFillStep(int half, int chunkBudget) {
    if (g_musFillHalf != half) { g_musFillHalf = half; g_musFillPos = 0; }

    short* out = g_musBuf + half * MUSIC_HALF_SAMPLES;
    int chunks = 0;

    while (g_musFillPos < MUSIC_HALF_SAMPLES) {
        if (g_musPcmLeft <= 0) {
            if (g_musEnded) break;
            if (chunkBudget && chunks >= chunkBudget) return false;
            musicFeed();
            SceShort16* pcm = 0;
            SceInt32 bytes = sceMp3Decode(g_musHandle, &pcm);
            if (bytes <= 0 || !pcm) {
                g_musEnded = 1;
                g_musEndReason = MUS_END_DECODER;

                if (g_musSamplesLeft != 0xFFFFFFFFu &&
                    g_musSamplesLeft > SAMPLE_RATE / 4) {
                    g_musCutShort++;
                    g_musCutLeftMs = g_musSamplesLeft / (SAMPLE_RATE / 1000);
                }
                break;
            }
            g_musPcmPtr  = (short*)pcm;

            g_musPcmLeft = bytes / 4;

            if ((unsigned int)g_musPcmLeft >= g_musSamplesLeft) {
                g_musPcmLeft = (int)g_musSamplesLeft;
                g_musSamplesLeft = 0;
                g_musEnded = 1;
                g_musEndReason = MUS_END_CAP;
                g_musLoopStops++;
                if (g_musPcmLeft <= 0) break;
            } else {
                g_musSamplesLeft -= (unsigned int)g_musPcmLeft;
            }
            chunks++;
        }
        unsigned int take = MUSIC_HALF_SAMPLES - g_musFillPos;
        if (take > (unsigned int)g_musPcmLeft) take = (unsigned int)g_musPcmLeft;
        short* dst = out + g_musFillPos;
        for (unsigned int i = 0; i < take; i++)
            dst[i] = (short)((g_musPcmPtr[i * 2] + g_musPcmPtr[i * 2 + 1]) >> 1);
        g_musPcmPtr  += take * 2;
        g_musPcmLeft -= (int)take;
        g_musFillPos += take;
    }

    if (g_musEnded && g_musFillPos == 0) {
        g_musFillHalf = -1;
        return true;
    }

    if (g_musFillPos < MUSIC_HALF_SAMPLES) {

        unsigned int ramp = g_musFillPos < 512 ? g_musFillPos : 512;
        short* tail = out + g_musFillPos - ramp;
        for (unsigned int i = 0; i < ramp; i++)
            tail[i] = (short)((int)tail[i] * (int)(ramp - i) / (int)ramp);
        memset(out + g_musFillPos, 0, (MUSIC_HALF_SAMPLES - g_musFillPos) * sizeof(short));
    }
    g_musFilled      = g_musFillPos;
    g_musReady[half] = 1;
    g_musFillHalf    = -1;
    return true;
}

static bool musicInitResource(void) {
    if (g_musResource) return true;
    if (sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC) < 0) return false;
    if (sceUtilityLoadModule(PSP_MODULE_AV_MP3) < 0)     return false;
    if (sceMp3InitResource() < 0)                        return false;
    g_musResource = true;
    return true;
}

static void musicRelease(void) {
    if (g_musHandle >= 0) { sceMp3ReleaseMp3Handle(g_musHandle); g_musHandle = -1; }
    if (g_musFile) { fclose(g_musFile); g_musFile = 0; }
    g_musPcmPtr = 0; g_musPcmLeft = 0;
}

static void musicReleaseResource(void) {
    musicRelease();
    if (!g_musResource) return;
    sceMp3TermResource();
    sceUtilityUnloadModule(PSP_MODULE_AV_MP3);
    sceUtilityUnloadModule(PSP_MODULE_AV_AVCODEC);
    g_musResource = false;
}

static void musicArmRetry(void) {
    g_musNextAt = sceKernelGetSystemTimeLow() + 2 * 1000 * 1000;
    if (!g_musNextAt) g_musNextAt = 1;
}

static void musicStart(void) {
    if (!g_musCount || g_channel < 0) return;
    if (!musicInitResource()) { g_musCount = 0; return; }

    if (!g_musBuf) {

        g_musBuf    = (short*)calloc(2 * MUSIC_HALF_SAMPLES, sizeof(short));

        g_musInBuf  = (unsigned char*)memalign(64, MUSIC_IN_BUF);
        g_musPcmBuf = (unsigned char*)memalign(64, MUSIC_PCM_BUF);
        if (!g_musBuf || !g_musInBuf || !g_musPcmBuf) {
            free(g_musBuf);    g_musBuf = 0;
            free(g_musInBuf);  g_musInBuf = 0;
            free(g_musPcmBuf); g_musPcmBuf = 0;
            g_musCount = 0;
            return;
        }
    }

    const Entry* e = &g_musIndex[musicPickTrack()];
    g_musFile = fopen(g_musPath, "rb");
    if (!g_musFile) { musicArmRetry(); return; }

    memset(g_musInBuf,  0, MUSIC_IN_BUF);
    memset(g_musPcmBuf, 0, MUSIC_PCM_BUF);

    SceMp3InitArg args;
    memset(&args, 0, sizeof(args));
    args.mp3StreamStart = g_musPcmBase + e->offset;
    args.mp3StreamEnd   = args.mp3StreamStart + e->frames;
    args.mp3Buf         = g_musInBuf;
    args.mp3BufSize     = MUSIC_IN_BUF;
    args.pcmBuf         = g_musPcmBuf;
    args.pcmBufSize     = MUSIC_PCM_BUF;

    g_musFeedLo = (unsigned int)args.mp3StreamStart;
    g_musFeedHi = (unsigned int)args.mp3StreamEnd;
    g_musSamplesLeft = musicSampleCap(e->frames);

    g_musHandle = sceMp3ReserveMp3Handle(&args);
    if (g_musHandle < 0) { musicRelease(); musicArmRetry(); return; }
    musicFeed();
    if (sceMp3Init(g_musHandle) < 0) { musicRelease(); musicArmRetry(); return; }

    g_musEnded = 0;
    g_musHalf = 0; g_musPos = 0;
    g_musReady[0] = 0; g_musReady[1] = 0;
    g_musLastSample = 0;
    g_musFillHalf = -1; g_musFillPos = 0;

    while (!musicFillStep(0, 0)) {}
    while (!musicFillStep(1, 0)) {}
    if (g_musEnded && !g_musFilled) { musicRelease(); musicArmRetry(); return; }
    g_musPlaying = 1;
}

static void musicArmGap(void) {
    extern bool g_worldBuilt;
    if (!g_worldBuilt) { g_musNextAt = 0; return; }
    g_musNextAt = sceKernelGetSystemTimeLow() + (unsigned int)(rand() % (20 * 60 * 3)) * 50000u;
    if (!g_musNextAt) g_musNextAt = 1;
}

void soundMusicStop(void) {
    musicLock();
    g_musPlaying = 0;
    g_musReady[0] = 0; g_musReady[1] = 0;
    g_musEnded = 1;
    musicRelease();
    musicArmGap();
    musicUnlock();
}

void soundPowerResume(void) {
    soundMusicStop();
}

void soundMusicUpdate(void) {

    extern volatile int g_powerSuspended;
    if (g_powerSuspended) {
        if (g_musHandle >= 0 || g_musFile) {
            g_musPlaying = 0; g_musReady[0] = 0; g_musReady[1] = 0; g_musEnded = 1;
            musicRelease();
            musicArmGap();
        }
        return;
    }
    if (!g_musCount || g_channel < 0) return;
    if (g_catVol[SND_CAT_MUSIC] <= 0.0f) return;

    if (g_musPlaying) {

        bool starving = !g_musReady[g_musHalf] ||
                        (MUSIC_HALF_SAMPLES - g_musPos) < MUSIC_HALF_SAMPLES / 4;
        int budget = starving ? 0 : MUSIC_CHUNKS_PER_CALL;
        if (g_musFillHalf >= 0) { musicFillStep(g_musFillHalf, budget); return; }
        for (int h = 0; h < 2; h++)
            if (!g_musReady[h] && !g_musEnded) { musicFillStep(h, budget); break; }
        return;
    }

    if (g_musHandle >= 0 || g_musFile) {
        musicRelease();
        musicArmGap();
        return;
    }

    if (g_musNextAt && (int)(sceKernelGetSystemTimeLow() - g_musNextAt) < 0)
        return;
    g_musNextAt = 0;
    musicStart();
}

static int musicThread(SceSize, void*) {

    bool raisedForDialog = false;
    while (!g_musQuit) {
        if (g_guDialogActive != raisedForDialog) {
            raisedForDialog = g_guDialogActive;
            sceKernelChangeThreadPriority(0, raisedForDialog ? 0x14 : 0x21);
        }
        musicLock();
        soundMusicUpdate();
        musicUnlock();
        sceKernelDelayThread(10 * 1000);
    }
    return 0;
}

static const struct { const char* prefix; unsigned char cat; } kCatPrefix[] = {

    { "step.",         SND_CAT_BLOCK    },
    { "fire.",         SND_CAT_BLOCK    },
    { "liquid.",       SND_CAT_BLOCK    },
    { "random.fizz",   SND_CAT_BLOCK    },

    { "mob.zombie",    SND_CAT_HOSTILE  },
    { "mob.skeleton",  SND_CAT_HOSTILE  },
    { "mob.spider",    SND_CAT_HOSTILE  },
    { "mob.creeper",   SND_CAT_HOSTILE  },

    { "mob.",          SND_CAT_FRIENDLY },

    { "random.bowhit", SND_CAT_FRIENDLY },

    { "damage.",       SND_CAT_PLAYER   },
    { "random.hurt",   SND_CAT_PLAYER   },
    { "random.eat",    SND_CAT_PLAYER   },
    { "random.burp",   SND_CAT_PLAYER   },
    { "random.splash", SND_CAT_PLAYER   },
    { "random.bow",    SND_CAT_PLAYER   },
    { "random.pop",    SND_CAT_PLAYER   },

    { "ambient.cave",    SND_CAT_AMBIENT  },
    { "ambient.weather", SND_CAT_AMBIENT  },
    { "random.orb",      SND_CAT_PLAYER   },
    { "random.levelup",  SND_CAT_PLAYER   },

    { "random.break",  SND_CAT_PLAYER   },
    { "random.drink",  SND_CAT_PLAYER   },
    { "random.click",  SND_CAT_UI       },
};

int categoryOf(const char* name) {
    for (unsigned i = 0; i < sizeof(kCatPrefix) / sizeof(*kCatPrefix); i++)
        if (strncmp(name, kCatPrefix[i].prefix, strlen(kCatPrefix[i].prefix)) == 0)
            return kCatPrefix[i].cat;
    return SND_CAT_BLOCK;
}

void soundPlay(const char* name, float volume, float pitch, int catOverride) {
    if (g_channel < 0 || !name || !name[0] || g_master <= 0.0f) return;
    if (volume <= 0.0f) return;

    const int cat = (catOverride >= 0 && catOverride < SND_CAT_COUNT) ? catOverride
                                                                       : categoryOf(name);
    volume *= g_catVol[cat];
    if (volume <= 0.0f) return;

    if (strcmp(name, "ambient.cave") == 0) { playCave(volume, pitch); return; }

    int first = findFirst(name);
    if (first < 0 && strcmp(name, "random.pop2") == 0) first = findFirst("random.pop");
    if (first < 0 && strcmp(name, "damage.hit") == 0) first = findFirst("random.hurt");
    if (first < 0 && strcmp(name, "random.orb") == 0) first = findFirst("random.pop");
    if (first < 0 && strcmp(name, "random.levelup") == 0) first = findFirst("random.orb");
    if (first < 0 && strcmp(name, "ambient.weather.rain") == 0) first = findFirst("liquid.water");
    if (first < 0) return;

    int variants = 1;
    while (first + variants < g_count &&
           strcmp(g_index[first + variants].name, name) == 0)
        variants++;
    const Entry* e = &g_index[first + (variants > 1 ? rand() % variants : 0)];

    Voice* s = 0;
    for (int v = 0; v < MAX_VOICES; v++) {
        if (!g_voices[v].playing) { s = &g_voices[v]; break; }
    }
    if (!s) return;

    if (volume > 1.0f) volume = 1.0f;
    if (pitch < 0.1f) pitch = 0.1f;
    if (pitch > 4.0f) pitch = 4.0f;

    s->frames     = g_pcm + e->offset;
    s->frameCount = e->frames;
    s->frame      = 0;
    s->frac       = 0;
    s->step       = (unsigned int)(((float)g_srcRate / SAMPLE_RATE) * pitch * 65536.0f);
    s->vol        = (int)(volume * 4096.0f);
    s->cat        = (unsigned char)cat;
    s->playing    = 1;
}

void soundStopWorld(void) {
    for (int v = 0; v < MAX_VOICES; v++)
        if (g_voices[v].cat != SND_CAT_UI) g_voices[v].playing = 0;
}

void soundStopAll(void) {

    for (int v = 0; v < MAX_VOICES; v++) g_voices[v].playing = 0;
}
