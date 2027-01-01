#include "engine_types.h"
#include "player_profile.h"
PlayerProfile g_player;
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <psputility.h>
#include <pspgum.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { float u, v; uint32_t col; float x, y, z; } UiVert;
typedef struct { uint32_t off, sz; } PpakEntry;
typedef struct { uint32_t head_vc, body_vc, armor_vc, hair_vc; uint8_t *ft, *bt, *at, *ht; UiVert *fv, *bv, *av, *hv; float cx, cy, cz, sc, hcy, hsc; } CharPack;
extern unsigned int g_title_list[65536];
extern UiVert g_quad[2];
extern volatile int g_active;
extern uint32_t g_frame_idx;
extern uint8_t *load_rgba_512(const char *path);
extern int dsfont_load(const char *path);
extern void dsfont_draw(float x, float y, float scale, uint32_t col, const char *s);
typedef struct { float dx, dy, dw, dh, u0, v0, u1, v1; uint32_t page; } UiWidget;
typedef struct { uint32_t count; UiWidget *items; uint8_t *atlas; } UiPack;
static UiVert __attribute__((aligned(16))) g_ui_batch[256];
static int load_ui_pack(UiPack *up, const char *path) {
    memset(up, 0, sizeof(*up));
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint32_t h[4]; PpakEntry e[2];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 2u || fread(e, sizeof(PpakEntry), 2, fp) != 2) { fclose(fp); return -1; }
    uint32_t cnt = e[0].sz / (uint32_t)sizeof(UiWidget);
    UiWidget *items = cnt ? (UiWidget *)memalign(16, e[0].sz) : NULL;
    uint8_t *atlas = (uint8_t *)memalign(16, e[1].sz);
    int ok = items && atlas;
    if (ok) { fseek(fp, (long)e[0].off, SEEK_SET); ok = fread(items, 1, e[0].sz, fp) == e[0].sz; }
    if (ok) { fseek(fp, (long)e[1].off, SEEK_SET); ok = fread(atlas, 1, e[1].sz, fp) == e[1].sz; }
    fclose(fp);
    if (!ok) { free(items); free(atlas); return -1; }
    up->count = cnt; up->items = items; up->atlas = atlas;
    sceKernelDcacheWritebackAll();
    return 0;
}
static void draw_ui_page(const UiPack *up, uint32_t page, int focus_row, int is_edit, const int tune[6], int hair_idx) {
    if (!up->atlas || !up->items) return;
    int n = 0;
    float focus_y = is_edit ? (48.0f + (float)focus_row * 19.0f) : ((focus_row == 4) ? 224.0f : (59.0f + (float)focus_row * 15.0f));
    const UiWidget *thumb_ref = NULL;
    for (uint32_t i = 0; i < up->count && n + 2 <= 256; ++i) {
        const UiWidget *w = &up->items[i];
        if (w->page != page) continue;
        if (is_edit && !thumb_ref && w->dw >= 4.0f && w->dw <= 20.0f && w->dh >= 4.0f && w->dh <= 20.0f) thumb_ref = w;
        uint32_t col = 0xFFFFFFFFu;
        if (!is_edit && w->dx < 160.0f && w->dw > 40.0f && w->dy >= 215.0f) col = (focus_row == 4) ? 0xFF4248C8u : 0xFF282B78u;
        else if (w->dx < 160.0f && w->dw > 40.0f && w->dy <= focus_y + 6.0f && (w->dy + w->dh) >= focus_y) col = 0xFF88D4FFu;
        g_ui_batch[n++] = (UiVert){ w->u0, w->v0, col, w->dx, w->dy, 0.0f };
        g_ui_batch[n++] = (UiVert){ w->u1, w->v1, col, w->dx + w->dw, w->dy + w->dh, 0.0f };
    }
    if (is_edit && thumb_ref) {
        for (int r = 0; r < 7 && n + 2 <= 256; ++r) {
            float frac = (r == 0) ? ((float)(hair_idx - 1) / 6.0f) : ((float)tune[r - 1] / 255.0f);
            float tx = 142.0f + frac * 116.0f;
            float ty = 50.0f + (float)r * 19.0f;
            uint32_t col = (r == focus_row) ? 0xFF70D8FFu : 0xFFE6DCC8u;
            g_ui_batch[n++] = (UiVert){ thumb_ref->u0, thumb_ref->v0, col, tx, ty, 0.0f };
            g_ui_batch[n++] = (UiVert){ thumb_ref->u1, thumb_ref->v1, col, tx + 8.0f, ty + 11.0f, 0.0f };
        }
    }
    if (!n) return;
    sceKernelDcacheWritebackAll();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexImage(0, 512, 512, 512, up->atlas);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, g_ui_batch);
}
static int read_ppak(const char *path, uint32_t meta[2], uint8_t **tex, UiVert **verts, uint32_t *out_vc) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint32_t h[4]; PpakEntry ent[3];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 3u) { fclose(fp); return -1; }
    if (fread(ent, sizeof(PpakEntry), 3, fp) != 3) { fclose(fp); return -1; }
    fseek(fp, (long)ent[0].off, SEEK_SET);
    if (fread(meta, 4, 2, fp) != 2) { fclose(fp); return -1; }
    uint8_t *tbuf = (uint8_t *)memalign(16, ent[1].sz);
    UiVert *vbuf = ent[2].sz ? (UiVert *)memalign(16, ent[2].sz) : NULL;
    fseek(fp, (long)ent[1].off, SEEK_SET);
    int ok = tbuf && fread(tbuf, 1, ent[1].sz, fp) == ent[1].sz;
    if (ok && ent[2].sz) { fseek(fp, (long)ent[2].off, SEEK_SET); ok = vbuf && fread(vbuf, 1, ent[2].sz, fp) == ent[2].sz; }
    fclose(fp);
    if (!ok) { free(tbuf); free(vbuf); return -1; }
    free(*tex); free(*verts); *tex = tbuf; *verts = vbuf;
    *out_vc = ent[2].sz / (uint32_t)sizeof(UiVert);
    sceKernelDcacheWritebackAll(); return 0;
}
static void load_gender_pack(CharPack *cp, int female) {
    FILE *fp = fopen(female ? "assets/face_f.ppak" : "assets/face_m.ppak", "rb");
    if (!fp) return;
    uint32_t h[4]; PpakEntry e[5];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 5u || fread(e, sizeof(PpakEntry), 5, fp) != 5) { fclose(fp); return; }
    uint8_t *ft = (uint8_t *)memalign(16, e[1].sz);
    UiVert  *fv = (UiVert *)memalign(16, e[2].sz);
    uint8_t *bt = (uint8_t *)memalign(16, e[3].sz);
    UiVert  *bv = (UiVert *)memalign(16, e[4].sz);
    int ok = ft && fv && bt && bv;
    if (ok) { fseek(fp, (long)e[1].off, SEEK_SET); ok = fread(ft, 1, e[1].sz, fp) == e[1].sz; }
    if (ok) { fseek(fp, (long)e[2].off, SEEK_SET); ok = fread(fv, 1, e[2].sz, fp) == e[2].sz; }
    if (ok) { fseek(fp, (long)e[3].off, SEEK_SET); ok = fread(bt, 1, e[3].sz, fp) == e[3].sz; }
    if (ok) { fseek(fp, (long)e[4].off, SEEK_SET); ok = fread(bv, 1, e[4].sz, fp) == e[4].sz; }
    fclose(fp);
    if (!ok) { free(ft); free(fv); free(bt); free(bv); return; }
    free(cp->ft); free(cp->fv); free(cp->bt); free(cp->bv);
    cp->ft = ft; cp->fv = fv; cp->head_vc = e[2].sz / (uint32_t)sizeof(UiVert);
    cp->bt = bt; cp->bv = bv; cp->body_vc = e[4].sz / (uint32_t)sizeof(UiVert);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (uint32_t i = 0; i < cp->body_vc; ++i) {
        UiVert *v = &cp->bv[i];
        if (v->x < x0) x0 = v->x; if (v->x > x1) x1 = v->x;
        if (v->y < y0) y0 = v->y; if (v->y > y1) y1 = v->y;
        if (v->z < z0) z0 = v->z; if (v->z > z1) z1 = v->z;
    }
    float hy0 = 1e9f, hy1 = -1e9f;
    for (uint32_t i = 0; i < cp->head_vc; ++i) {
        if (cp->fv[i].y < hy0) hy0 = cp->fv[i].y;
        if (cp->fv[i].y > hy1) hy1 = cp->fv[i].y;
    }
    cp->cx = 0.5f * (x0 + x1); cp->cy = 0.5f * (y0 + y1); cp->cz = 0.5f * (z0 + z1);
    cp->sc = (y1 - y0 > 0.001f) ? (1.0f / (y1 - y0)) : 1.0f;
    cp->hcy = 0.5f * (hy0 + hy1);
    cp->hsc = (hy1 - hy0 > 0.001f) ? (0.25f / (hy1 - hy0)) : cp->sc;
    sceKernelDcacheWritebackAll();
}
static void load_class_pack(CharPack *cp, int female, int cls) {
    char path[40]; uint32_t meta[2] = { 0u, 0u };
    snprintf(path, sizeof(path), "assets/class_%c%d.ppak", female ? 'f' : 'm', cls);
    (void)read_ppak(path, meta, &cp->at, &cp->av, &cp->armor_vc);
}
static void load_hair_pack(CharPack *cp, int female, int idx) {
    char path[40]; uint32_t meta[2] = { 0u, 0u };
    snprintf(path, sizeof(path), "assets/hair_%c%d.ppak", female ? 'f' : 'm', idx);
    (void)read_ppak(path, meta, &cp->ht, &cp->hv, &cp->hair_vc);
}
static uint32_t pack_rgb(int r, int g, int b) {
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return 0xFF000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}
typedef struct { uint32_t vc, nsliders; float *base; float *deltas; } FaceMorph;
static int load_face_morph(FaceMorph *fm, const char *path) {
    memset(fm, 0, sizeof(*fm));
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint32_t h[4]; PpakEntry e[3];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 3u || fread(e, sizeof(PpakEntry), 3, fp) != 3) { fclose(fp); return -1; }
    uint32_t meta[2] = { 0u, 0u };
    fseek(fp, (long)e[0].off, SEEK_SET);
    if (fread(meta, 4, 2, fp) != 2) { fclose(fp); return -1; }
    float *base = (float *)memalign(16, e[1].sz);
    float *deltas = (float *)memalign(16, e[2].sz);
    int ok = base && deltas;
    if (ok) { fseek(fp, (long)e[1].off, SEEK_SET); ok = fread(base, 1, e[1].sz, fp) == e[1].sz; }
    if (ok) { fseek(fp, (long)e[2].off, SEEK_SET); ok = fread(deltas, 1, e[2].sz, fp) == e[2].sz; }
    fclose(fp);
    if (!ok) { free(base); free(deltas); return -1; }
    fm->vc = meta[0]; fm->nsliders = meta[1]; fm->base = base; fm->deltas = deltas;
    return 0;
}
static void apply_face_morph(CharPack *cp, const FaceMorph *fm, const int mw[6]) {
    if (!cp->fv || !fm->base || !fm->deltas || cp->head_vc != fm->vc || fm->nsliders < 6u) return;
    uint32_t n = fm->vc;
    for (uint32_t i = 0; i < n; ++i) {
        float x = fm->base[i * 3u + 0u];
        float y = fm->base[i * 3u + 1u];
        float z = fm->base[i * 3u + 2u];
        for (uint32_t k = 0; k < 6u; ++k) {
            float w = (float)mw[k] / 100.0f;
            uint32_t di = (k * n + i) * 3u;
            x += w * fm->deltas[di + 0u];
            y += w * fm->deltas[di + 1u];
            z += w * fm->deltas[di + 2u];
        }
        cp->fv[i].x = x; cp->fv[i].y = y; cp->fv[i].z = z;
    }
    sceKernelDcacheWritebackAll();
}
static void tint_verts(UiVert *v, uint32_t vc, uint32_t col) {
    if (!v) return;
    for (uint32_t i = 0; i < vc; ++i) v[i].col = col;
}
static void draw_model(const CharPack *cp, int x0, int y0, int x1, int y1, float ex, float ey, float dist, float yaw, uint32_t skin, uint32_t hair, int bust) {
    sceGuScissor(x0, y0, x1, y1);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_DEPTH_TEST); sceGuDepthFunc(GU_GEQUAL); sceGuDepthRange(65535, 0);
    tint_verts(cp->fv, cp->head_vc, skin);
    tint_verts(cp->hv, cp->hair_vc, hair);
    sceKernelDcacheWritebackAll();
    sceGuTexWrap(GU_REPEAT, GU_REPEAT); sceGuTexScale(1.0f, 1.0f);
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
    sceGumPerspective(34.0f, 480.0f / 272.0f, 0.2f, 25.0f);
    float cam_y = bust ? 0.0f : ey;
    ScePspFVector3 eye = { ex, cam_y, dist }, tgt = { ex, cam_y, 0.0f }, up = { 0.0f, 1.0f, 0.0f };
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity(); sceGumLookAt(&eye, &tgt, &up);
    float use_sc = bust ? cp->hsc : cp->sc;
    float use_cy = bust ? (cp->hcy - 0.055f) : cp->cy;
    ScePspFVector3 sc = { use_sc, use_sc, use_sc }, tr = { -cp->cx, -use_cy, -cp->cz };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumRotateY(yaw); sceGumScale(&sc); sceGumTranslate(&tr); sceGumUpdateMatrix();
    if (bust) {
        if (cp->head_vc && cp->ft && cp->fv) { sceGuColor(skin); sceGuTexImage(0, 256, 256, 256, cp->ft); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)cp->head_vc, 0, cp->fv); }
    } else if (cp->armor_vc && cp->at && cp->av) {
        if (cp->head_vc && cp->ft && cp->fv) { sceGuColor(skin); sceGuTexImage(0, 256, 256, 256, cp->ft); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)cp->head_vc, 0, cp->fv); }
        sceGuColor(0xFFFFFFFFu); sceGuTexImage(0, 256, 256, 256, cp->at); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)cp->armor_vc, 0, cp->av);
    } else if (cp->body_vc && cp->bt && cp->bv) {
        sceGuColor(skin); sceGuTexImage(0, 256, 256, 256, cp->bt); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)cp->body_vc, 0, cp->bv);
    }
    if (cp->hair_vc && cp->ht && cp->hv) { sceGuEnable(GU_ALPHA_TEST); sceGuAlphaFunc(GU_GREATER, 0x40, 0xFF); sceGuColor(hair); sceGuTexImage(0, 256, 256, 256, cp->ht); sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)cp->hair_vc, 0, cp->hv); sceGuDisable(GU_ALPHA_TEST); }
    sceGuColor(0xFFFFFFFFu); sceGuScissor(0, 0, 480, 272); sceGuDisable(GU_DEPTH_TEST);
}
static void open_psp_osk(char name_buf[17], SceCtrlData *pad, uint32_t *prev) {
    unsigned short desc[16] = { 'C','h','a','r','a','c','t','e','r',' ','N','a','m','e', 0 };
    unsigned short intext[17];
    unsigned short outtext[17];
    memset(intext, 0, sizeof(intext));
    memset(outtext, 0, sizeof(outtext));
    for (int i = 0; i < 16 && name_buf[i]; ++i) intext[i] = (unsigned short)(unsigned char)name_buf[i];
    SceUtilityOskData data;
    memset(&data, 0, sizeof(data));
    data.language = PSP_UTILITY_OSK_LANGUAGE_ENGLISH;
    data.lines = 1;
    data.unk_24 = 1;
    data.inputtype = PSP_UTILITY_OSK_INPUTTYPE_ALL;
    data.desc = desc;
    data.intext = intext;
    data.outtextlength = 16;
    data.outtextlimit = 16;
    data.outtext = outtext;
    SceUtilityOskParams params;
    memset(&params, 0, sizeof(params));
    params.base.size = sizeof(params);
    params.base.language = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH;
    params.base.buttonSwap = PSP_UTILITY_ACCEPT_CROSS;
    params.base.graphicsThread = 17;
    params.base.accessThread = 19;
    params.base.fontThread = 18;
    params.base.soundThread = 16;
    params.datacount = 1;
    params.data = &data;
    if (sceUtilityOskInitStart(&params) < 0) return;
    while (g_active) {
        sceGuStart(GU_DIRECT, g_title_list);
        sceGuScissor(0, 0, 480, 272);
        sceGuClearColor(0xFF0E0A0Au);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        sceGuFinish();
        sceGuSync(0, 0);
        int st = sceUtilityOskGetStatus();
        if (st == PSP_UTILITY_DIALOG_VISIBLE) sceUtilityOskUpdate(1);
        else if (st == PSP_UTILITY_DIALOG_QUIT) sceUtilityOskShutdownStart();
        else if (st == PSP_UTILITY_DIALOG_NONE) break;
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
        ++g_frame_idx;
    }
    if (data.result == PSP_UTILITY_OSK_RESULT_CHANGED) {
        int w = 0;
        for (int i = 0; i < 16 && outtext[i]; ++i) {
            unsigned short ch = outtext[i];
            if (ch >= 32u && ch <= 126u) name_buf[w++] = (char)ch;
        }
        if (w > 0) name_buf[w] = '\0';
    }
    sceCtrlReadBufferPositive(pad, 1);
    *prev = pad->Buttons;
}
static int32_t read_be32(const uint8_t *b) {
    return (int32_t)(((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | (uint32_t)b[3]);
}
int run_char_creation(SceCtrlData *pad, uint32_t *prev) {
    uint8_t rows[10][288]; memset(rows, 0, sizeof(rows));
    FILE *cf = fopen("assets/classes.bin", "rb");
    if (cf) { uint32_t h[4]; if (fread(h, 4, 4, cf) == 4 && h[0] == 0x534C4344u) (void)fread(rows, 288u, 10u, cf); fclose(cf); }
    static const uint32_t kOffs[8] = { 0x03u, 0x07u, 0x0Bu, 0x0Fu, 0x13u, 0x17u, 0x1Bu, 0x1Fu };
    static const char *kStats[8] = { "Vitality", "Intelligence", "Endurance", "Strength", "Dexterity", "Magic", "Faith", "Luck" };
    static const char *kClasses[10] = { "Soldier", "Knight", "Hunter", "Priest", "Magician", "Wanderer", "Barbarian", "Thief", "Temple Knight", "Royalty" };
    static const char *kNames[6] = { "Slayer", "Ostrava", "Biorr", "Yuria", "Freke", "Selen" };
    static const char *kSliders[15] = { "Hair Style", "Skin Red", "Skin Green", "Skin Blue", "Hair Red", "Hair Green", "Hair Blue", "Brow Height", "Nose Length", "Nose Width", "Cheek Width", "Jaw Width", "Chin Length", "Randomize", "Similar Face" };
    UiPack uip;
    int has_ui = (load_ui_pack(&uip, "assets/create_ui.ppak") == 0);
    uint8_t *pg_prof = has_ui ? NULL : load_rgba_512("assets/cc_page_profile.rgba");
    uint8_t *pg_edit = has_ui ? NULL : load_rgba_512("assets/cc_page_faceedit.rgba");
    dsfont_load("assets/dsfont.bin");
    CharPack cp; memset(&cp, 0, sizeof(cp));
    int mode = 0, row = 0, name_idx = 0, gender = 1, cls = 1, hair_idx = 1, edit_row = 0, ok = 0;
    char custom_name[17] = "Slayer";
    int tune[6] = { 245, 240, 235, 120, 105, 95 };
    int morph_w[6] = { 0, 0, 0, 0, 0, 0 };
    FaceMorph fm; int has_fm = (load_face_morph(&fm, "assets/face_morph.ppak") == 0);
    float yaw = 0.0f;
    load_gender_pack(&cp, gender); load_class_pack(&cp, gender, cls); load_hair_pack(&cp, gender, hair_idx); load_hair_pack(&cp, gender, hair_idx);
    while (g_active) {
        sceCtrlReadBufferPositive(pad, 1);
        uint32_t pr = pad->Buttons & ~(*prev); *prev = pad->Buttons;
        float ax = ((float)pad->Lx - 128.0f) / 128.0f;
        if (ax > 0.2f || ax < -0.2f) yaw -= ax * 0.06f;
        if (mode == 0) {
            if (pr & PSP_CTRL_UP) row = (row + 4) % 5;
            if (pr & PSP_CTRL_DOWN) row = (row + 1) % 5;
            if (row == 0 && (pr & PSP_CTRL_LEFT)) { name_idx = (name_idx + 5) % 6; snprintf(custom_name, sizeof(custom_name), "%s", custom_name); }
            if (row == 0 && (pr & PSP_CTRL_RIGHT)) { name_idx = (name_idx + 1) % 6; snprintf(custom_name, sizeof(custom_name), "%s", custom_name); }
            if (row == 1 && (pr & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) { gender = !gender; load_gender_pack(&cp, gender); load_class_pack(&cp, gender, cls); load_hair_pack(&cp, gender, hair_idx); }
            if (row == 2 && (pr & PSP_CTRL_LEFT)) { cls = (cls + 9) % 10; load_class_pack(&cp, gender, cls); }
            if (row == 2 && (pr & PSP_CTRL_RIGHT)) { cls = (cls + 1) % 10; load_class_pack(&cp, gender, cls); }
            if (pr & PSP_CTRL_CIRCLE) { ok = 0; break; }
            if (pr & (PSP_CTRL_CROSS | PSP_CTRL_START)) { if (row == 0 && (pr & PSP_CTRL_CROSS)) { open_psp_osk(custom_name, pad, prev); continue; }
                if (row == 3) { mode = 1; continue; } if (row == 4 || (pr & PSP_CTRL_START)) { ok = 1; break; } }
        } else {
            if (pr & PSP_CTRL_UP) edit_row = (edit_row + 14) % 15;
            if (pr & PSP_CTRL_DOWN) edit_row = (edit_row + 1) % 15;
            if (edit_row == 0) {
                if (pr & PSP_CTRL_LEFT) { hair_idx = (hair_idx == 1) ? 7 : hair_idx - 1; load_hair_pack(&cp, gender, hair_idx); }
                if (pr & PSP_CTRL_RIGHT) { hair_idx = (hair_idx % 7) + 1; load_hair_pack(&cp, gender, hair_idx); }
            } else if (edit_row <= 6) {
                int ti = edit_row - 1;
                if ((pad->Buttons & PSP_CTRL_LEFT) && tune[ti] > 0) tune[ti] -= 2;
                if ((pad->Buttons & PSP_CTRL_RIGHT) && tune[ti] < 255) tune[ti] += 2;
            } else if (edit_row <= 12) {
                int mi = edit_row - 7;
                int chg = 0;
                if ((pad->Buttons & PSP_CTRL_LEFT) && morph_w[mi] > -100) { morph_w[mi] -= 4; chg = 1; }
                if ((pad->Buttons & PSP_CTRL_RIGHT) && morph_w[mi] < 100) { morph_w[mi] += 4; chg = 1; }
                if (chg && has_fm) apply_face_morph(&cp, &fm, morph_w);
            } else if (pr & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) {
                uint32_t seed = g_frame_idx * 1664525u + 1013904223u;
                if (edit_row == 13) {
                    for (int k = 0; k < 6; ++k) { seed = seed * 1664525u + 1013904223u; morph_w[k] = (int)((seed >> 16) % 161u) - 80; }
                    if (has_fm) apply_face_morph(&cp, &fm, morph_w);
                    hair_idx = (int)((seed >> 8) % 7u) + 1;
                    load_hair_pack(&cp, gender, hair_idx);
                    int base = 145 + (int)((seed >> 12) % 105u);
                    tune[0] = base;
                    tune[1] = base - 8 - (int)((seed >> 16) % 12u);
                    tune[2] = base - 16 - (int)((seed >> 20) % 18u);
                    tune[3] = 45 + (int)((seed >> 4) % 190u);
                    tune[4] = 35 + (int)((seed >> 9) % 175u);
                    tune[5] = 30 + (int)((seed >> 14) % 165u);
                } else {
                    for (int k = 0; k < 6; ++k) {
                        seed = seed * 1664525u + 1013904223u;
                        int d = (int)((seed >> 16) % 25u) - 12;
                        int nv = tune[k] + d;
                        tune[k] = (nv < 0) ? 0 : (nv > 255 ? 255 : nv);
                    }
                }
            }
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
        if (has_ui) {
            draw_ui_page(&uip, (uint32_t)mode, mode ? edit_row : row, mode, tune, hair_idx);
        } else if (bg) {
            g_quad[0] = (UiVert){ 0.0f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f, 0.0f };
            g_quad[1] = (UiVert){ 480.0f, 272.0f, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
            sceGuTexImage(0, 512, 512, 512, bg);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
        }
        if (mode == 0) {
            draw_model(&cp, 292, 60, 431, 238, -0.45f, 0.0f, 4.3f, yaw, 0xFFB8B8B8u, 0xFF909090u, 0);
            draw_model(&cp, 148, 78, 286, 238, 0.0f, 0.0f, 1.85f, yaw, skin, hair, 1);
        } else {
            draw_model(&cp, 292, 36, 464, 236, -0.58f, 0.0f, 1.85f, yaw, skin, hair, 1);
        }
        char buf[64];
        if (mode == 0) {
            uint32_t gold = 0xFF78B4CEu, dim = 0xFF9EA0A4u, hi = 0xFFFFFFFFu;
            dsfont_draw(46.0f, 10.0f, 0.56f, 0xFFE6DEC8u, "Create Profile");
            dsfont_draw(38.0f, 34.0f, 0.37f, 0xFF8AA8BAu, "Edit your character's appearance.");
            dsfont_draw(54.0f, 60.0f, 0.38f, (row == 0) ? hi : gold, "Name");
            dsfont_draw(54.0f, 75.0f, 0.38f, (row == 1) ? hi : gold, "Gender");
            dsfont_draw(54.0f, 90.0f, 0.38f, (row == 2) ? hi : gold, "Class");
            dsfont_draw(54.0f, 105.0f, 0.34f, (row == 3) ? hi : dim, "Edit Appearance");
            dsfont_draw(192.0f, 60.0f, 0.38f, (row == 0) ? hi : 0xFFDCD8CEu, custom_name);
            dsfont_draw(150.0f, 75.0f, 0.38f, (row == 1) ? 0xFF4AC8FFu : 0xFF4298C8u, "<");
            dsfont_draw(192.0f, 75.0f, 0.38f, (row == 1) ? hi : 0xFFDCD8CEu, gender ? "Female" : "Male");
            dsfont_draw(276.0f, 75.0f, 0.38f, (row == 1) ? 0xFF4AC8FFu : 0xFF4298C8u, ">");
            dsfont_draw(150.0f, 90.0f, 0.38f, (row == 2) ? 0xFF4AC8FFu : 0xFF4298C8u, "<");
            dsfont_draw(192.0f, 90.0f, 0.38f, (row == 2) ? hi : 0xFFDCD8CEu, kClasses[cls]);
            dsfont_draw(276.0f, 90.0f, 0.38f, (row == 2) ? 0xFF4AC8FFu : 0xFF4298C8u, ">");
            dsfont_draw(86.0f, 226.0f, 0.44f, (row == 4) ? hi : 0xFFD8D0C8u, "OK");
            int sum = 0;
            for (int s = 0; s < 8; ++s) {
                int v = (int)rows[cls][kOffs[s]]; sum += v;
                float sy = 67.0f + (float)s * 14.0f;
                dsfont_draw(316.0f, sy, 0.37f, 0xFF8EB6CCu, kStats[s]);
                snprintf(buf, sizeof(buf), "%2d", v);
                dsfont_draw(412.0f, sy, 0.37f, 0xFFE6DCC8u, buf);
            }
            dsfont_draw(316.0f, 183.0f, 0.37f, 0xFF8EB6CCu, "Soul Level");
            snprintf(buf, sizeof(buf), "%2d", (sum - 79 < 1) ? 1 : (sum - 79));
            dsfont_draw(412.0f, 183.0f, 0.37f, 0xFFE6DCC8u, buf);
            dsfont_draw(36.0f, 253.0f, 0.34f, 0xFFC8B89Eu, "D-Pad: Select Item   X: Select   O: Back   Analog: Rotate");
        } else {
            int start_i = (edit_row >= 9) ? (edit_row - 8) : 0;
            for (int row_vis = 0; row_vis < 9; ++row_vis) {
                int i = start_i + row_vis;
                if (i <= 6) {
                    int val = (i == 0) ? hair_idx : tune[i - 1];
                    snprintf(buf, sizeof(buf), "%s: %d", kSliders[i], val);
                } else if (i <= 12) {
                    snprintf(buf, sizeof(buf), "%s: %d", kSliders[i], morph_w[i - 7]);
                } else {
                    snprintf(buf, sizeof(buf), "[ %s ]", kSliders[i]);
                }
                dsfont_draw(24.0f, 48.0f + (float)row_vis * 19.0f, 0.38f, (i == edit_row) ? 0xFF70D8FFu : 0xFFE6DCC8u, buf);
            }
            dsfont_draw(24.0f, 232.0f, 0.36f, 0xFFE6DCC8u, "O / Start: Done   Analog: Rotate");
        }
        sceGuFinish(); sceGuSync(0, 0);
        sceDisplayWaitVblankStart(); sceGuSwapBuffers(); ++g_frame_idx;
    }
    free(cp.ft); free(cp.fv); free(cp.bt); free(cp.at); free(cp.ht); free(cp.bv); free(cp.av); free(cp.hv);
    free(fm.base); free(fm.deltas); free(uip.items); free(uip.atlas); free(pg_prof); free(pg_edit);
    if (ok) {
        memset(&g_player, 0, sizeof(g_player));
        snprintf(g_player.name, sizeof(g_player.name), "%s", custom_name);
        g_player.gender = gender;
        g_player.cls_idx = cls;
        g_player.hair_idx = hair_idx;
        for (int i = 0; i < 6; ++i) { g_player.tune[i] = tune[i]; g_player.morph_w[i] = morph_w[i]; }
        int sum = 0;
        for (int i = 0; i < 8; ++i) { g_player.stats[i] = (int)rows[cls][kOffs[i]]; sum += g_player.stats[i]; }
        g_player.soul_level = (sum - 79 < 1) ? 1 : (sum - 79);
        g_player.max_hp = 350 + g_player.stats[0] * 25; g_player.hp = g_player.max_hp;
        g_player.max_mp = 50 + g_player.stats[1] * 8;   g_player.mp = g_player.max_mp;
        g_player.max_st = 70 + g_player.stats[2] * 3;   g_player.st = g_player.max_st;
        g_player.wep_r = read_be32(&rows[cls][0x3C]);
        g_player.wep_l = read_be32(&rows[cls][0x40]);
        g_player.armor_id[0] = read_be32(&rows[cls][0x4C]);
        g_player.armor_id[1] = read_be32(&rows[cls][0x50]);
        g_player.armor_id[2] = read_be32(&rows[cls][0x54]);
        g_player.armor_id[3] = read_be32(&rows[cls][0x58]);
    }
    return ok;
}
