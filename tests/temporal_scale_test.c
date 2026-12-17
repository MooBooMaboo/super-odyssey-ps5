// Unit tests for temporal upscaler render-size calculation (DLSS, FSR 2/3.1/4, XeSS).
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "nvn/vulkan/temporal_scale.h"

static int g_fail;

#define CHECK(cond, fmt, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: " fmt "\n", ##__VA_ARGS__); \
        g_fail++; \
    } \
} while (0)

int main(void) {
    static const struct { const char *name; double w, h; } displays[] = {
        {"1080p (16:9)",       1920, 1080},
        {"1440p (16:9)",       2560, 1440},
        {"4K (16:9)",          3840, 2160},
        {"Steam Deck (16:10)", 1280,  800},
        {"1600p (16:10)",      2560, 1600},
        {"Ultrawide (21:9)",   3440, 1440},
    };
    static const struct { const char *name; double scale; bool native; } modes[] = {
        {"DLAA / Native AA", 1.0,       true},
        {"Quality (1.5x)",   2.0 / 3.0, false},
        {"Balanced (1.7x)",  1.0 / 1.7, false},
        {"Perf (2.0x)",      0.5,       false},
        {"XeSS Perf (2.3x)", 1.0 / 2.3, false},
    };

    for (size_t d = 0; d < sizeof displays / sizeof *displays; d++) {
        double vw = displays[d].w, vh = displays[d].h;
        double disp_ar = vw / vh;
        for (size_t m = 0; m < sizeof modes / sizeof *modes; m++) {
            double rw = 0, rh = 0;
            temporal_render_size_calc(vw, vh, modes[m].scale, 60.0, &rw, &rh);
            printf("%-18s | %-16s | %4.0fx%-4.0f -> %4.0fx%-4.0f (x=%.1f%% y=%.1f%%)\n",
                   displays[d].name, modes[m].name, rw, rh, vw, vh, 100.0 * rw / vw, 100.0 * rh / vh);

            if (modes[m].native) {
                CHECK(rw == vw && rh == vh, "%s %s expected exact %.0fx%.0f, got %.0fx%.0f",
                      displays[d].name, modes[m].name, vw, vh, rw, rh);
            } else {
                CHECK(rw < vw && rh < vh, "%s %s must be strictly smaller than display (%.0fx%.0f vs %.0fx%.0f)",
                      displays[d].name, modes[m].name, rw, rh, vw, vh);
                CHECK((int)rw % 16 == 0, "%s %s width %.0f not multiple of 16", displays[d].name, modes[m].name, rw);
                CHECK((int)rh % 60 == 0, "%s %s height %.0f not multiple of 60", displays[d].name, modes[m].name, rh);
                double ren_ar = rw / rh;
                double skew = fabs(ren_ar - disp_ar) / disp_ar;
                CHECK(skew < 0.015, "%s %s aspect ratio skew %.3f%% too large (%.0fx%.0f)",
                      displays[d].name, modes[m].name, skew * 100.0, rw, rh);
                double sx = rw / vw, sy = rh / vh;
                CHECK(fabs(sx - modes[m].scale) < 0.05 && fabs(sy - modes[m].scale) < 0.05,
                      "%s %s scale drifted too far from %.3f (got %.3f x %.3f)",
                      displays[d].name, modes[m].name, modes[m].scale, sx, sy);
            }
        }
    }

    // Exact canonical 16:9 DLSS/FSR check: 1080p, 1440p, 4K Quality (66.7%) & Performance (50%)
    double rw, rh;
    temporal_render_size_calc(1920, 1080, 2.0 / 3.0, 60.0, &rw, &rh);
    CHECK(rw == 1280 && rh == 720, "1080p Quality must be 1280x720, got %.0fx%.0f", rw, rh);
    temporal_render_size_calc(1920, 1080, 0.5, 60.0, &rw, &rh);
    CHECK(rw == 960 && rh == 540, "1080p Performance must be 960x540, got %.0fx%.0f", rw, rh);
    temporal_render_size_calc(2560, 1440, 2.0 / 3.0, 60.0, &rw, &rh);
    CHECK(rw == 1712 && rh == 960, "1440p Quality must be 1712x960, got %.0fx%.0f", rw, rh);
    temporal_render_size_calc(2560, 1440, 0.5, 60.0, &rw, &rh);
    CHECK(rw == 1280 && rh == 720, "1440p Performance must be 1280x720, got %.0fx%.0f", rw, rh);
    temporal_render_size_calc(3840, 2160, 2.0 / 3.0, 60.0, &rw, &rh);
    CHECK(rw == 2560 && rh == 1440, "4K Quality must be 2560x1440, got %.0fx%.0f", rw, rh);
    temporal_render_size_calc(3840, 2160, 0.5, 60.0, &rw, &rh);
    CHECK(rw == 1920 && rh == 1080, "4K Performance must be 1920x1080, got %.0fx%.0f", rw, rh);

    if (g_fail) {
        fprintf(stderr, "temporal_scale_test: %d failures\n", g_fail);
        return 1;
    }
    printf("temporal_scale_test: all checks passed\n");
    return 0;
}
