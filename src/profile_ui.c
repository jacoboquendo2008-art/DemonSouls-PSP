#include "engine_types.h"
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float u, v; uint32_t col; float x, y, z; } UiVert;
typedef struct { uint32_t fvc, hvc, head_vc; uint8_t *ft, *ht; UiVert *fv, *hv; float cx, cy, cz, sc; } HeadMesh;

extern unsigned int g_title_list[65536];
extern UiVert g_quad[2];
extern volatile int g_active;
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
    hp->fvc = h[1]; hp->hvc = h[2]; hp->head_vc = (h[3] > 0u && h[3] <= h[1]) ? h[3] : h[1];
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
    free(hp->ft); free(hp->ht); free(hp->fv); free(hp->hv);
    memset(hp, 0, sizeof(*hp));
}

static uint32_t pack_rgb(int r, int g, int b) {
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return 0xFF000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}
static void draw_model(const HeadMesh *hp, int x0, int y0, int x1, int y1, float ex, float ey, float dist, float yaw, uint32_t skin, uint32_t hair, int bust_only) {
    sceGuScissor(x0, y0, x1, y1);
    sceGuEnable(GU_DEPTH_TEST); sceGuDepthFunc(GU_GEQUAL); sceGuDepthRange(65535, 0);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT); sceGuTexScale(1.0f, 1.0f);
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
    sceGumPerspective(34.0f, 480.0f / 272.0f, 0.2f, 25.0f);
    ScePspFVector3 eye = { ex, ey, dist }, tgt = { ex, ey, 0.0f }, up = { 0.0f, 1.0f, 0.0f };
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity(); sceGumLookAt(&eye, &tgt, &up);
    ScePspFVector3 sc = { hp->sc, hp->sc, hp->sc }, tr = { -hp->cx, -hp->cy, -hp->cz };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumRotateY(yaw); sceGumScale(&sc); sceGumTranslate(&tr); sceGumUpdateMatrix();
    if (hp->fvc) {
        sceGuColor(skin);
        sceGuTexImage(0, 256, 256, 256, hp->ft);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, bust_only ? (int)hp->head_vc : (int)hp->fvc, 0, hp->fv);
    }
    if (hp->hvc) {
        sceGuColor(hair);
        sceGuTexImage(0, 256, 256, 256, hp->ht);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)hp->hvc, 0, hp->hv);
    }
    sceGuColor(0xFFFFFFFFu); sceGuScissor(0, 0, 480, 272); sceGuDisable(GU_DEPTH_TEST);
}

int run_char_creation(SceCtrlData *pad, uint32_t *prev) {
    uint8_t rows[10][288]; memset(rows, 0, sizeof(rows));
    FILE *cf = fopen("assets/classes.bin", "rb");
    if (cf) { uint32_t h[4]; if (fread(h, 4, 4, cf) == 4 && h[0] == 0x534C4344u) (void)fread(rows, 288u, 10u, cf); fclose(cf); }
    static const uint32_t kOffs[8] = { 0x03u, 0x07u, 0x0Bu, 0x0Fu, 0x13u, 0x17u, 0x1Bu, 0x1Fu };
    static const char *kStats[8] = { "Vitality", "Intelligence", "Endurance", "Strength", "Dexterity", "Magic", "Faith", "Luck" };
    static const char *kClasses[10] = { "Soldier", "Knight", "Hunter", "Priest", "Magician", "Wanderer", "Barbarian", "Thief", "Temple Knight", "Royalty" };
    static const char *kNames[6] = { "Slayer", "Ostrava", "Biorr", "Yuria", "Freke", "Selen" };
    static const char *kSliders[6] = { "Skin Red", "Skin Green", "Skin Blue", "Hair Red", "Hair Green", "Hair Blue" };

    uint8_t *pg_prof = load_rgba_512("assets/cc_page_profile.rgba");
    uint8_t *pg_edit = load_rgba_512("assets/cc_page_faceedit.rgba");
    dsfont_load("assets/dsfont.bin");

    HeadMesh hp; int has = (load_head(&hp, "assets/head_preview.bin") == 0);
    int mode = 0; /* 0 = Create Profile, 1 = Edit Appearance */
    int row = 0, name_idx = 0, gender = 1, cls = 1, edit_row = 0, ok = 0;
    int tune[6] = { 215, 195, 180, 90, 75, 65 };
    float yaw = 0.0f;

    while (g_active) {
        sceCtrlReadBufferPositive(pad, 1);
        uint32_t pr = pad->Buttons & ~(*prev); *prev = pad->Buttons;
        float ax = ((float)pad->Lx - 128.0f) / 128.0f;
        if (ax > 0.2f || ax < -0.2f) yaw += ax * 0.06f;

        if (mode == 0) {
            if (pr & PSP_CTRL_UP)   row = (row + 4) % 5;
            if (pr & PSP_CTRL_DOWN) row = (row + 1) % 5;
            if (row == 0 && (pr & PSP_CTRL_LEFT))  name_idx = (name_idx + 5) % 6;
            if (row == 0 && (pr & PSP_CTRL_RIGHT)) name_idx = (name_idx + 1) % 6;
            if (row == 1 && (pr & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) gender = !gender;
            if (row == 2 && (pr & PSP_CTRL_LEFT))  cls = (cls + 9) % 10;
            if (row == 2 && (pr & PSP_CTRL_RIGHT)) cls = (cls + 1) % 10;
            if (pr & PSP_CTRL_CIRCLE) { ok = 0; break; }
            if (pr & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
                if (row == 3) { mode = 1; continue; }
                if (row == 4 || (pr & PSP_CTRL_START)) { ok = 1; break; }
            }
        } else {
            if (pr & PSP_CTRL_UP)   edit_row = (edit_row + 5) % 6;
            if (pr & PSP_CTRL_DOWN) edit_row = (edit_row + 1) % 6;
            if ((pad->Buttons & PSP_CTRL_LEFT) && tune[edit_row] > 0)    tune[edit_row] -= 2;
            if ((pad->Buttons & PSP_CTRL_RIGHT) && tune[edit_row] < 255) tune[edit_row] += 2;
            if (pr & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) mode = 0;
        }

        uint32_t skin = pack_rgb(tune[0], tune[1], tune[2]);
        uint32_t hair = pack_rgb(tune[3], tune[4], tune[5]);
        uint8_t *bg = mode ? pg_edit : pg_prof;

        sceKernelDcacheWritebackAll();
        sceGuStart(GU_DIRECT, g_title_list);
        sceGuScissor(0, 0, 480, 272); sceGuDisable(GU_DEPTH_TEST);
        sceGuClearColor(0xFF0E0A0Au); sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        if (bg) {
            g_quad[0] = (UiVert){ 0.0f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f, 0.0f };
            g_quad[1] = (UiVert){ 480.0f, 272.0f, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
            sceGuTexImage(0, 512, 512, 512, bg);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
        }
        if (has) {
            draw_model(&hp, 292, 60, 431, 238, -0.45f, 0.0f, 4.3f, yaw, 0xFFB8B8B8u, 0xFF909090u, 0);
            draw_model(&hp, 148, 105, 286, 238, 0.0f, 0.42f, 1.05f, yaw, skin, hair, 1);
        }

        char buf[64];
        if (mode == 0) {
            dsfont_draw(46.0f, 10.0f,  0.56f, 0xFFEDE4D2u, "Create Profile");
            dsfont_draw(38.0f, 34.0f,  0.38f, 0xFFCBB696u, "Edit your character's appearance.");
            dsfont_draw(54.0f, 60.0f,  0.38f, (row == 0) ? 0xFF70D8FFu : 0xFFE6DCC8u, "Name");
            dsfont_draw(54.0f, 75.0f,  0.38f, (row == 1) ? 0xFF70D8FFu : 0xFFE6DCC8u, "Gender");
            dsfont_draw(54.0f, 90.0f,  0.38f, (row == 2) ? 0xFF70D8FFu : 0xFFE6DCC8u, "Class");
            dsfont_draw(54.0f, 105.0f, 0.34f, (row == 3) ? 0xFF70D8FFu : 0xFFE6DCC8u, "Edit Appearance");
            dsfont_draw(194.0f, 60.0f, 0.38f, (row == 0) ? 0xFF70D8FFu : 0xFFE6DCC8u, kNames[name_idx]);
            dsfont_draw(194.0f, 75.0f, 0.38f, (row == 1) ? 0xFF70D8FFu : 0xFFE6DCC8u, gender ? "Female" : "Male");
            dsfont_draw(194.0f, 90.0f, 0.38f, (row == 2) ? 0xFF70D8FFu : 0xFFE6DCC8u, kClasses[cls]);
            dsfont_draw(86.0f, 226.0f, 0.44f, (row == 4) ? 0xFF70D8FFu : 0xFFE6DCC8u, "OK");
            int sum = 0;
            for (int s = 0; s < 8; ++s) {
                int v = (int)rows[cls][kOffs[s]];
                sum += v;
                float sy = 67.0f + (float)s * 14.0f;
                dsfont_draw(316.0f, sy, 0.37f, 0xFFE6DCC8u, kStats[s]);
                snprintf(buf, sizeof(buf), "%2d", v);
                dsfont_draw(412.0f, sy, 0.37f, 0xFFE6DCC8u, buf);
            }
            dsfont_draw(316.0f, 183.0f, 0.37f, 0xFFE6DCC8u, "Soul Level");
            snprintf(buf, sizeof(buf), "%2d", (sum - 79 < 1) ? 1 : (sum - 79));
            dsfont_draw(412.0f, 183.0f, 0.37f, 0xFFE6DCC8u, buf);
            dsfont_draw(36.0f, 253.0f, 0.34f, 0xFFC8B89Eu, "D-Pad: Select Item   X: Select   O: Back   Analog: Rotate");
        } else {
            for (int i = 0; i < 6; ++i) {
                snprintf(buf, sizeof(buf), "%s: %d", kSliders[i], tune[i]);
                dsfont_draw(24.0f, 62.0f + (float)i * 22.0f, 0.40f, (i == edit_row) ? 0xFF70D8FFu : 0xFFE6DCC8u, buf);
            }
            dsfont_draw(24.0f, 226.0f, 0.38f, 0xFFE6DCC8u, "O / Start: Done");
        }
        sceGuFinish(); sceGuSync(0, 0);
        sceDisplayWaitVblankStart(); sceGuSwapBuffers(); ++g_frame_idx;
    }
    free(pg_prof); free(pg_edit); free_head(&hp);
    return ok;
}