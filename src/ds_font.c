#include <pspkernel.h>
#include <pspgu.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct { float u, v; uint32_t col; float x, y, z; } FontVert;
typedef struct { float u0, v0, u1, v1; int16_t pre, w, adv, page; } DsGlyph;
static DsGlyph g_glyphs[95];
static uint8_t *g_tex = NULL;
static FontVert __attribute__((aligned(16))) g_fv[256];
int dsfont_load(const char *path) {
    if (g_tex) return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint32_t h[4];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x46534444u || h[1] != 95u) { fclose(fp); return -1; }
    if (fread(g_glyphs, sizeof(DsGlyph), 95, fp) != 95) { fclose(fp); return -1; }
    size_t tb = 512u * 512u * 4u;
    g_tex = (uint8_t *)memalign(16, tb);
    if (!g_tex || fread(g_tex, 1, tb, fp) != tb) { free(g_tex); g_tex = NULL; fclose(fp); return -1; }
    fclose(fp);
    sceKernelDcacheWritebackAll();
    return 0;
}
void dsfont_draw(float x, float y, float scale, uint32_t col, const char *s) {
    if (!g_tex || !s) return;
    float cx = x, gh = 26.0f * scale;
    int n = 0;
    while (*s && n + 2 <= 256) {
        unsigned char c = (unsigned char)*s++;
        if (c < 32u || c > 126u) continue;
        const DsGlyph *g = &g_glyphs[c - 32u];
        if (g->w > 0) {
            float gx = cx + (float)g->pre * scale;
            float gw = (float)g->w * scale;
            g_fv[n++] = (FontVert){ g->u0, g->v0, col, gx, y, 0.0f };
            g_fv[n++] = (FontVert){ g->u1, g->v1, col, gx + gw, y + gh, 0.0f };
        }
        cx += (float)g->adv * scale;
    }
    if (!n) return;
    sceKernelDcacheWritebackAll();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexImage(0, 512, 512, 512, g_tex);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, g_fv);
}
