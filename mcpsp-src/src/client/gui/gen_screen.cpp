#include "client/gui/gen_screen.h"
#include "gpu/gu.h"
#include "gpu/texture.h"
#include "gpu/sprite.h"
#include "gpu/font.h"
#include <pspgu.h>
#include <cstdio>

void drawGeneratingScreen(MenuState& s, int percent, const char* status, const char* title) {
    guOrtho();
    sceGuDisable(GU_DEPTH_TEST);

    if (s.haveBg) {
        drawDirtBackground(s);
    }

    const float cx = VW / 2.0f, cy = VH / 2.0f;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    if (s.haveFont) {
        float tw = fontTextWidth(&s.font, title) * UI_SCALE;
        fontDrawTextShadow(&s.font, (VW * UI_SCALE - tw) / 2.0f, (cy - 22.0f) * UI_SCALE,
                            title, 0xFFFFFFFFu, UI_SCALE);

        float sw = fontTextWidth(&s.font, status) * UI_SCALE;
        fontDrawTextShadow(&s.font, (VW * UI_SCALE - sw) / 2.0f, (cy - 4.0f) * UI_SCALE,
                            status, 0xFFE0E0E0u, UI_SCALE);
    }

    const float barW = 140.0f, barH = 5.0f;
    float bx = (cx - barW * 0.5f) * UI_SCALE;
    float by = (cy + 14.0f) * UI_SCALE;
    float bw = barW * UI_SCALE;
    float bh = barH * UI_SCALE;
    // Crisp 1px black frame + recessed dark track + bright Minecraft green fill
    drawRect(bx - 1.0f, by - 1.0f, bw + 2.0f, bh + 2.0f, 0xFF000000u);
    drawRect(bx, by, bw, bh, 0xFF383838u);
    if (percent > 0) {
        float fillW = bw * ((float)percent / 100.0f);
        drawRect(bx, by, fillW, bh, 0xFF60E060u);
        drawRect(bx, by, fillW, 1.0f, 0xFFA0FFA0u);
    }
    if (s.haveFont) {
        char pct[12];
        snprintf(pct, sizeof(pct), "%d%%", percent);
        float pw = fontTextWidth(&s.font, pct) * UI_SCALE;
        fontDrawTextShadow(&s.font, (VW * UI_SCALE - pw) / 2.0f, by + bh + 6.0f,
                           pct, 0xFFA0A0A0u, UI_SCALE);
    }

    sceGuEnable(GU_DEPTH_TEST);
}
