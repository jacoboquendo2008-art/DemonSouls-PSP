#include "engine_types.h"
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { float u, v; uint32_t col; float x, y, z; } UiVert;
typedef struct { uint32_t fvc, hvc; uint8_t *ft, *ht; UiVert *fv, *hv; float cx, cy, cz, sc; } HeadMesh;
extern unsigned int g_title_list[65536];
extern UiVert g_quad[2];
extern volatile int g_active;
extern void *g_fb0, *g_fb1;
extern uint32_t g_frame_idx;
extern uint8_t *load_rgba_512(const char *path);
extern int dsfont_load(const char *path);
extern void dsfont_draw(float x, float y, float scale, uint32_t col, const char *s);
static int load_head(HeadMesh *hp, const char *path) {
    memset(hp, 0, sizeof(*hp));
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint32_t h[4];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x48534544u) { fclose(fp); return -1; }
    size_t tb = 256u * 256u * 4u;
    hp->fvc = h[1]; hp->hvc = h[2];
    hp->ft = (uint8_t *)memalign(16, tb); hp->ht = (uint8_t *)memalign(16, tb);
    hp->fv = hp->fvc ? (UiVert *)memalign(16, hp->fvc * sizeof(UiVert)) : NULL;
    hp->hv = hp->hvc ? (UiVert *)memalign(16, hp->hvc * sizeof(UiVert)) : NULL;
    int ok = hp->ft && hp->ht && fread(hp->ft, 1, tb, fp) == tb && fread(hp->ht, 1, tb, fp) == tb &&
        (!hp->fvc || (hp->fv && fread(hp->fv, sizeof(UiVert), hp->fvc, fp) == hp->fvc)) &&
        (!hp->hvc || (hp->hv && fread(hp->hv, sizeof(UiVert), hp->hvc, fp) == hp->hvc));
    fclose(fp);
    if (!ok) { free(hp->ft); free(hp->ht); free(hp->fv); free(hp->hv); memset(hp, 0, sizeof(*hp)); return -1; }
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (uint32_t i = 0; i < hp->fvc; ++i) {
        UiVert *v = &hp->fv[i];
        if (v->x < x0) x0 = v->x; if (v->x > x1) x1 = v->x;
        if (v->y < y0) y0 = v->y; if (v->y > y1) y1 = v->y;
        if (v->z < z0) z0 = v->z; if (v->z > z1) z1 = v->z;
    }
    hp->cx = 0.5f * (x0 + x1); hp->cy = 0.5f * (y0 + y1); hp->cz = 0.5f * (z0 + z1);
    hp->sc = (y1 - y0 > 0.001f) ? (1.0f / (y1 - y0)) : 1.0f;
    sceKernelDcacheWritebackAll();
    return 0;
}
static void free_head(HeadMesh *hp) {
    free(hp->ft); free(hp->ht); free(hp->fv); free(hp->hv); memset(hp, 0, sizeof(*hp));
}
static void draw_head(const HeadMesh *hp, int x0, int y0, int x1, int y1, float ex, float yaw, uint32_t tint) {
    sceGuScissor(x0, y0, x1, y1);
    sceGuEnable(GU_DEPTH_TEST); sceGuDepthFunc(GU_GEQUAL); sceGuDepthRange(65535, 0);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT); sceGuTexScale(1.0f, 1.0f);
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
    sceGumPerspective(34.0f, 480.0f / 272.0f, 0.2f, 25.0f);
    ScePspFVector3 eye = { ex, 0.0f, 4.2f }, tgt = { ex, 0.0f, 0.0f }, up = { 0.0f, 1.0f, 0.0f };
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity(); sceGumLookAt(&eye, &tgt, &up);
    ScePspFVector3 sc = { hp->sc, hp->sc, hp->sc }, tr = { -hp->cx, -hp->cy, -hp->cz };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumRotateY(yaw); sceGumScale(&sc); sceGumTranslate(&tr); sceGumUpdateMatrix();
    if (hp->fvc) { sceGuColor(tint); sceGuTexImage(0, 256, 256, 256, hp->ft); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)hp->fvc, 0, hp->fv); }
    if (hp->hvc) { sceGuColor(0xFFFFFFFFu); sceGuTexImage(0, 256, 256, 256, hp->ht); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)hp->hvc, 0, hp->hv); }
    sceGuColor(0xFFFFFFFFu); sceGuScissor(0, 0, 480, 272); sceGuDisable(GU_DEPTH_TEST);
}
int run_char_creation(SceCtrlData *pad, uint32_t *prev) {
    uint8_t rows[10][288]; memset(rows, 0, sizeof(rows));
    FILE *cf = fopen("assets/classes.bin", "rb");
    if (cf) { uint32_t h[4]; if (fread(h, 4, 4, cf) == 4 && h[0] == 0x534C4344u) (void)fread(rows, 288u, 10u, cf); fclose(cf); }
    static const uint32_t kOffs[8] = { 0x03u, 0x07u, 0x0Bu, 0x0Fu, 0x13u, 0x17u, 0x1Bu, 0x1Fu };
    static const char *kStats[8] = { "Vitality", "Intelligence", "Endurance", "Strength", "Dexterity", "Magic", "Faith", "Luck" };
    static const char *kClasses[10] = { "Soldier", "Knight", "Hunter", "Priest", "Magician", "Wanderer", "Barbarian", "Thief", "Temple Knight", "Royalty" };
    uint8_t *pages[3] = {
        load_rgba_512("assets/cc_page_profile.rgba"),
        load_rgba_512("assets/cc_page_faceedit.rgba"),
        load_rgba_512("assets/cc_page_features.rgba")
    };
    int page = 0;
    dsfont_load("assets/dsfont.bin");
    uint8_t *bg = pages[0];
    HeadMesh hp; int has = (load_head(&hp, "assets/head_preview.bin") == 0);
    int row = 1, gender = 1, cls = 9, ok = 0; float yaw = 0.0f;
    while (g_active) {
        sceCtrlReadBufferPositive(pad, 1);
        uint32_t pr = pad->Buttons & ~(*prev); *prev = pad->Buttons;
        if (pr & PSP_CTRL_LTRIGGER) { page = (page + 2) % 3; bg = pages[page]; }
        if (pr & PSP_CTRL_RTRIGGER) { page = (page + 1) % 3; bg = pages[page]; }
        if (pr & PSP_CTRL_UP) row = (row + 2) % 3;
        if (pr & PSP_CTRL_DOWN) row = (row + 1) % 3;
        if (row == 0 && (pr & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) gender = !gender;
        if (row == 1) { if (pr & PSP_CTRL_LEFT) cls = (cls + 9) % 10; if (pr & PSP_CTRL_RIGHT) cls = (cls + 1) % 10; }
        if (pr & PSP_CTRL_CIRCLE) { ok = 0; break; }
        if (pr & (PSP_CTRL_CROSS | PSP_CTRL_START)) { if (row == 2 || (pr & PSP_CTRL_START)) { ok = 1; break; } }
        float ax = ((float)pad->Lx - 128.0f) / 128.0f;
        if (ax > 0.2f || ax < -0.2f) yaw += ax * 0.06f;
        sceKernelDcacheWritebackAll();
        sceGuStart(GU_DIRECT, g_title_list);
        sceGuScissor(0, 0, 480, 272); sceGuDisable(GU_DEPTH_TEST);
        sceGuClearColor(0xFF0E0A0Au); sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        float ry[3] = { 62.0f, 82.0f, 214.0f };
        if (bg) {
            g_quad[0] = (UiVert){ 0.0f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f, 0.0f };
            g_quad[1] = (UiVert){ 480.0f, 272.0f, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
            sceGuTexImage(0, 512, 512, 512, bg);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
        }
        if (has) draw_head(&hp, 148, 105, 286, 238, -0.08f, yaw, 0xFFFFFFFFu);
        char buf[64];
        dsfont_draw(52.0f, 59.0f, 0.42f, (row == 0) ? 0xFF70D8FFu : 0xFFE6DCC8u, gender ? "Female" : "Male");
        dsfont_draw(52.0f, 74.0f, 0.42f, (row == 1) ? 0xFF70D8FFu : 0xFFE6DCC8u, kClasses[cls]);
        dsfont_draw(52.0f, 226.0f, 0.45f, (row == 2) ? 0xFF70D8FFu : 0xFFE6DCC8u, "OK");
        for (int s = 0; s < 8; ++s) {
            snprintf(buf, sizeof(buf), "%s %d", kStats[s], (int)rows[cls][kOffs[s]]);
            dsfont_draw(316.0f, 67.0f + (float)s * 14.0f, 0.38f, 0xFFE6DCC8u, buf);
        }
        sceGuFinish(); sceGuSync(0, 0);
        for (int s = 0; s < 8; ++s) {
        }
        sceDisplayWaitVblankStart(); sceGuSwapBuffers(); ++g_frame_idx;
    }
    free(pages[0]); free(pages[1]); free(pages[2]); free_head(&hp); return ok;
}
