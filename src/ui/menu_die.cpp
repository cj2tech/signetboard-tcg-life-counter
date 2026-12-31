// The menu button on the game screen: the D20 from the logo in the colors of the
// theme's dice, with the menu lines on it. Drawn once each time the theme changes.
#include "ui.h"
#include "theme.h"
#include <math.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

static constexpr int W = 46, H = 52;
static constexpr float K = H / 152.0f;      // the die is 152 units high in the logo
static constexpr float R = 66, r = 36, C = 0.8660254f;
struct Pt { float x, y; };
// Corners of the die, clockwise from the top, then of the triangle in the middle
static const Pt P[9] = {{0, -R}, {R * C, -R / 2}, {R * C, R / 2}, {0, R}, {-R * C, R / 2}, {-R * C, -R / 2},
                        {0, -r}, {r * C, r / 2}, {-r * C, r / 2}};
struct Facet { uint8_t a, b, c; float light; };      // light: as in the logo
static const Facet F[10] = {{6, 7, 8, 0.10f},  {0, 1, 6, 0.30f},   {0, 5, 6, 0.48f},   {1, 7, 6, -0.12f},  {5, 8, 6, 0.04f},
                            {1, 2, 7, -0.28f}, {5, 4, 8, -0.06f}, {2, 3, 7, -0.46f}, {4, 3, 8, -0.22f}, {3, 7, 8, -0.32f}};

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float cover(float d) { return clamp01(d + 0.5f); }      // d: pixels inside
static float seg(float x, float y, Pt a, Pt b)                 // distance to a line
{
    const float dx = b.x - a.x, dy = b.y - a.y, t = clamp01(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy));
    return hypotf(x - a.x - t * dx, y - a.y - t * dy);
}
static float side(float x, float y, Pt a, Pt b) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }
static lv_color_t mix(lv_color_t a, lv_color_t b, float t) { return lv_color_mix(a, b, (uint8_t)(clamp01(t) * 255)); }

const lv_img_dsc_t *ui_menu_die()
{
    static uint8_t *px;
    static lv_img_dsc_t img;
    static int drawn = -1;
    if (drawn == theme::current()) return &img;
    static constexpr size_t SIZE = W * H * LV_IMG_PX_SIZE_ALPHA_BYTE;
#ifdef ESP_PLATFORM
    if (!px) px = (uint8_t *)heap_caps_malloc(SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);    // not from LVGL's small share of internal memory
#endif
    if (!px) px = (uint8_t *)lv_mem_alloc(SIZE);
    if (!px) return nullptr;
    drawn = theme::current();
    uint32_t col[5];
    ui_die_colors(col);
    const lv_color_t body = lv_color_hex(col[0]), face = lv_color_hex(col[1]), edge = lv_color_hex(col[2]), ink = lv_color_hex(col[3]);
    const lv_color_t low = lv_color_hex(col[4] ? col[4] : col[1]), rim = theme::bg();
    const lv_color_t dark = lv_color_brightness(ink) > 128 ? lv_color_mix(lv_color_black(), body, 190) : lv_color_mix(lv_color_white(), face, 170);
    uint8_t *o = px;
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const float X = i + 0.5f - W / 2.0f, Y = j + 0.5f - H / 2.0f, x = X / K, y = Y / K;
            // pixels inside a hexagon whose flat sides are left and right
            const float ax = fabsf(X), hex = fmaxf(ax, ax * 0.5f + fabsf(Y) * C);
            const float out = 76 * C * K - hex, in = 67 * C * K - hex;
            lv_color_t c = rim;
            if (in > -1) {
                int f = 0;
                for (int k = 0; k < 10; k++) {
                    const float a = side(x, y, P[F[k].a], P[F[k].b]), b = side(x, y, P[F[k].b], P[F[k].c]), d = side(x, y, P[F[k].c], P[F[k].a]);
                    if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) { f = k; break; }
                    if (k == 9) f = y < 0 ? (x > 0 ? 1 : 2) : (x > 0 ? 7 : 8);
                }
                lv_color_t base = f ? mix(body, face, 0.45f) : face;
                if (col[4]) base = mix(low, base, y / (2 * R) + 0.5f);
                const float l = F[f].light;
                c = mix(l > 0 ? lv_color_white() : lv_color_black(), base, fabsf(l) * 0.75f);
                float d = 1e9f;
                for (int k = 0; k < 10; k++) {
                    d = fminf(d, seg(x, y, P[F[k].a], P[F[k].b]));
                    d = fminf(d, seg(x, y, P[F[k].b], P[F[k].c]));
                    d = fminf(d, seg(x, y, P[F[k].c], P[F[k].a]));
                }
                c = mix(edge, c, cover(0.5f - d * K) * 0.8f);
                c = mix(edge, c, cover(1.6f - in));       // outline
                c = mix(c, rim, cover(in));
                for (int m = -1; m <= 1; m++) {           // the menu lines, 20 x 3
                    const float q = hypotf(fmaxf(ax - 8.5f, 0), Y - m * 7);
                    c = mix(dark, c, cover(3.0f - q));
                    c = mix(ink, c, cover(1.5f - q));
                }
            }
            memcpy(o, &c, sizeof c);
            o[sizeof c] = (uint8_t)(cover(out) * 255);
            o += LV_IMG_PX_SIZE_ALPHA_BYTE;
        }
    }
    img.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    img.header.w = W;
    img.header.h = H;
    img.data_size = SIZE;
    img.data = px;
    lv_img_cache_invalidate_src(&img);
    return &img;
}
