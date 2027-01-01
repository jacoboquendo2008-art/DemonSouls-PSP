#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <malloc.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "player_profile.h"
extern void dsfont_draw(float x, float y, float scale, uint32_t col, const char *s);
typedef struct { float u, v; uint32_t col; float x, y, z; } MapVert;
typedef struct { uint32_t off, sz; } PpakEnt;
extern unsigned int g_title_list[65536];
extern MapVert g_quad[2];
extern volatile int g_active;
void play_opening_cutscene(void) {
    FILE *fp = fopen("assets/opening.pvid", "rb");
    if (!fp) return;
    uint32_t h[4];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x44495650u || h[3] == 0u) { fclose(fp); return; }
    uint32_t w = h[1], ht = h[2], nf = h[3];
    size_t fsz = (size_t)w * (size_t)ht * 2u;
    uint16_t *fbufs[2] = { (uint16_t *)memalign(16, fsz), (uint16_t *)memalign(16, fsz) };
    if (!fbufs[0] || !fbufs[1]) { free(fbufs[0]); free(fbufs[1]); fclose(fp); return; }
    SceCtrlData pad; sceCtrlReadBufferPositive(&pad, 1);
    uint32_t prev = pad.Buttons;
    for (uint32_t i = 0; i < nf && g_active; ++i) {
        sceCtrlReadBufferPositive(&pad, 1);
        uint32_t pr = pad.Buttons & ~prev; prev = pad.Buttons;
        if (pr & (PSP_CTRL_START | PSP_CTRL_CROSS)) break;
        uint16_t *fbuf = fbufs[i & 1u];
        if (fread(fbuf, 1, fsz, fp) != fsz) break;
        g_quad[0] = (MapVert){ 0.0f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f, 0.0f };
        g_quad[1] = (MapVert){ (float)w, (float)ht, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
        sceKernelDcacheWritebackAll();
        for (int r = 0; r < 4 && g_active; ++r) {
            sceGuStart(GU_DIRECT, g_title_list);
            sceGuDisable(GU_DEPTH_TEST);
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(GU_PSM_5650, 0, 0, 0);
            sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
            sceGuTexImage(0, 256, 256, 256, fbuf);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
            sceGuDisable(GU_DEPTH_TEST);
        char hbuf[96];
        snprintf(hbuf, sizeof(hbuf), "%s  |  %s  SL %d", g_player.name[0] ? g_player.name : "Slayer", kClsNames[ci], g_player.soul_level);
        dsfont_draw(12.0f, 8.0f, 0.36f, 0xFFE6DCC8u, hbuf);
        snprintf(hbuf, sizeof(hbuf), "HP %d/%d  MP %d/%d  ST %d/%d", g_player.hp, g_player.max_hp, g_player.mp, g_player.max_mp, g_player.st, g_player.max_st);
        dsfont_draw(12.0f, 22.0f, 0.34f, 0xFF8EB6CCu, hbuf);
        snprintf(hbuf, sizeof(hbuf), "R:%ld  L:%ld", (long)g_player.wep_r, (long)g_player.wep_l);
        dsfont_draw(12.0f, 252.0f, 0.33f, 0xFFC8B89Eu, hbuf);
        sceGuFinish(); sceGuSync(0, 0);
            sceDisplayWaitVblankStart(); sceGuSwapBuffers();
        }
    }
    sceGuStart(GU_DIRECT, g_title_list);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuFinish(); sceGuSync(0, 0);
    free(fbufs[0]); free(fbufs[1]); fclose(fp);
}
typedef struct { uint32_t tex_idx, first_v, count, pad; } MapBatch;
void run_tutorial_map(void) {
    FILE *fp = fopen("assets/m08_00_00_00.pmap", "rb");
    if (!fp) return;
    uint32_t h[4]; PpakEnt ent[4];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 4u) { fclose(fp); return; }
    if (fread(ent, sizeof(PpakEnt), 4, fp) != 4) { fclose(fp); return; }
    uint32_t meta[2] = { 0u, 0u };
    fseek(fp, (long)ent[0].off, SEEK_SET);
    if (fread(meta, 4, 2, fp) != 2) { fclose(fp); return; }
    uint8_t  *texs    = ent[1].sz ? (uint8_t  *)memalign(16, ent[1].sz) : NULL;
    MapBatch *batches = ent[2].sz ? (MapBatch *)memalign(16, ent[2].sz) : NULL;
    MapVert  *verts   = ent[3].sz ? (MapVert  *)memalign(16, ent[3].sz) : NULL;
    int ok = texs && batches && verts;
    if (ok) { fseek(fp, (long)ent[1].off, SEEK_SET); ok = fread(texs, 1, ent[1].sz, fp) == ent[1].sz; }
    if (ok) { fseek(fp, (long)ent[2].off, SEEK_SET); ok = fread(batches, 1, ent[2].sz, fp) == ent[2].sz; }
    if (ok) { fseek(fp, (long)ent[3].off, SEEK_SET); ok = fread(verts, 1, ent[3].sz, fp) == ent[3].sz; }
    fclose(fp);
    if (!ok) { free(texs); free(batches); free(verts); return; }
    static const char *kClsNames[10] = { "Soldier", "Knight", "Hunter", "Priest", "Magician", "Wanderer", "Barbarian", "Thief", "Temple Knight", "Royalty" };
    int ci = (g_player.cls_idx >= 0 && g_player.cls_idx < 10) ? g_player.cls_idx : 0;
    float move_spd = 0.28f + (float)g_player.stats[4] * 0.008f;
    float px = verts[0].x, py = verts[0].y + 2.0f, pz = verts[0].z, yaw = 0.0f;
    sceKernelDcacheWritebackAll();
    SceCtrlData pad;
    while (g_active) {
        sceCtrlReadBufferPositive(&pad, 1);
        if (pad.Buttons & PSP_CTRL_START) break;
        if (pad.Buttons & PSP_CTRL_LEFT)  yaw += 0.04f;
        if (pad.Buttons & PSP_CTRL_RIGHT) yaw -= 0.04f;
        if (pad.Buttons & PSP_CTRL_LTRIGGER) py -= 0.25f;
        if (pad.Buttons & PSP_CTRL_RTRIGGER) py += 0.25f;
        float ax = ((float)pad.Lx - 128.0f) / 128.0f;
        float ay = ((float)pad.Ly - 128.0f) / 128.0f;
        if (fabsf(ax) > 0.2f || fabsf(ay) > 0.2f) {
            float s = sinf(yaw), c = cosf(yaw);
            px += (ay * s + ax * c) * move_spd;
            pz += (ay * c - ax * s) * move_spd;
        }
        sceGuStart(GU_DIRECT, g_title_list);
        sceGuScissor(0, 0, 480, 272);
        sceGuDisable(GU_CULL_FACE);
        sceGuEnable(GU_DEPTH_TEST); sceGuDepthFunc(GU_GEQUAL); sceGuDepthRange(65535, 0);
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        sceGuTexWrap(GU_REPEAT, GU_REPEAT);
        sceGuTexScale(1.0f, 1.0f);
        sceGuClearColor(0xFF14110Fu); sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
        sceGumPerspective(55.0f, 480.0f / 272.0f, 0.3f, 240.0f);
        ScePspFVector3 eye = { px, py, pz };
        ScePspFVector3 tgt = { px - sinf(yaw), py - 0.1f, pz - cosf(yaw) };
        ScePspFVector3 up  = { 0.0f, 1.0f, 0.0f };
        sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity(); sceGumLookAt(&eye, &tgt, &up);
        sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix();
        for (uint32_t b = 0; b < meta[1]; ++b) {
            const MapBatch *mb = &batches[b];
            if (!mb->count || mb->tex_idx >= meta[0]) continue;
            sceGuTexImage(0, 128, 128, 128, texs + (size_t)mb->tex_idx * (128u * 128u * 4u));
            sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)mb->count, 0, verts + mb->first_v);
        }
        sceGuDisable(GU_DEPTH_TEST);
        char hbuf[96];
        snprintf(hbuf, sizeof(hbuf), "%s  |  %s  SL %d", g_player.name[0] ? g_player.name : "Slayer", kClsNames[ci], g_player.soul_level);
        dsfont_draw(12.0f, 8.0f, 0.36f, 0xFFE6DCC8u, hbuf);
        snprintf(hbuf, sizeof(hbuf), "HP %d/%d  MP %d/%d  ST %d/%d", g_player.hp, g_player.max_hp, g_player.mp, g_player.max_mp, g_player.st, g_player.max_st);
        dsfont_draw(12.0f, 22.0f, 0.34f, 0xFF8EB6CCu, hbuf);
        snprintf(hbuf, sizeof(hbuf), "R:%ld  L:%ld", (long)g_player.wep_r, (long)g_player.wep_l);
        dsfont_draw(12.0f, 252.0f, 0.33f, 0xFFC8B89Eu, hbuf);
        sceGuFinish(); sceGuSync(0, 0);
        sceDisplayWaitVblankStart(); sceGuSwapBuffers();
    }
    free(texs); free(batches); free(verts);
}
