#include <psppower.h>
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
#include <pspaudio.h>
typedef struct { float u, v; uint32_t col; float x, y, z; } MapVert;
typedef struct { uint32_t off, sz; } PpakEnt;
typedef struct { uint32_t tex_idx, first_v, count, pad; } MapBatch;
typedef struct { float cx, cz, rad; } BatchBound;
typedef struct { uint32_t first, count, bones; float dur; } AnimClip;
typedef struct { uint32_t nclips; AnimClip clips[16]; float *samples; } AnimBank;
typedef struct { float u, v; uint32_t col; float x, y, z; uint8_t bi[4]; float bw[4]; } SkinVert;
typedef struct {
    uint32_t part_vc[3], total_vc;
    uint8_t *ptex[3];
    SkinVert *rest;
    MapVert *posed;
} SkinnedArmor;
static void skin_load_path(SkinnedArmor *sa, const char *path);
static void skin_load(SkinnedArmor *sa, char g, int ci);
static void skin_pose_and_draw(SkinnedArmor *sa, const AnimBank *ab, uint32_t cid, float t);
typedef struct {
    uint32_t head_vc, armor_vc, hair_vc;
    uint8_t *ft, *at, *ht;
    MapVert *fv, *av, *hv;
    SkinnedArmor skin;
    SkinnedArmor wpn;
} WorldPlayer;
extern unsigned int g_title_list[65536];
extern MapVert g_quad[2];
extern volatile int g_active;
extern void dsfont_draw(float x, float y, float scale, uint32_t col, const char *s);
static uint32_t wp_abgr(int r, int g, int b) {
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return 0xFF000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}
static void anim_load(AnimBank *ab, const char *path) {
    memset(ab, 0, sizeof(*ab));
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    uint32_t h[4]; PpakEnt e[2];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 2u || fread(e, sizeof(PpakEnt), 2, fp) != 2) { fclose(fp); return; }
    uint32_t nc = (h[3] <= 16u) ? h[3] : 16u;
    fseek(fp, (long)e[0].off, SEEK_SET);
    if (fread(ab->clips, sizeof(AnimClip), nc, fp) != nc) { fclose(fp); return; }
    float *buf = e[1].sz ? (float *)memalign(16, e[1].sz) : NULL;
    fseek(fp, (long)e[1].off, SEEK_SET);
    if (!buf || fread(buf, 1, e[1].sz, fp) != e[1].sz) { free(buf); fclose(fp); return; }
    fclose(fp);
    ab->nclips = nc; ab->samples = buf;
}
static void anim_sample_root(const AnimBank *ab, uint32_t cid, float t, float *oy, float *pitch, float *roll) {
    *oy = 0.0f; *pitch = 0.0f; *roll = 0.0f;
    if (!ab->samples || cid >= ab->nclips) return;
    const AnimClip *c = &ab->clips[cid];
    if (!c->count || !c->bones) return;
    float dur = (c->dur > 0.01f) ? c->dur : 1.0f;
    float u = fmodf(t, dur) / dur;
    uint32_t fi = (uint32_t)(u * (float)c->count);
    if (fi >= c->count) fi = c->count - 1u;
    uint32_t bi = (c->bones > 1u) ? 1u : 0u;
    const float *m = &ab->samples[((c->first + fi) * c->bones + bi) * 12u];
    *oy = m[7] * 0.12f;
}
static void wp_load_3chunk(const char *path, uint8_t **tex, MapVert **verts, uint32_t *vc, uint32_t tint) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    uint32_t h[4]; PpakEnt e[3];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 3u || fread(e, sizeof(PpakEnt), 3, fp) != 3) { fclose(fp); return; }
    uint8_t *tb = (uint8_t *)memalign(16, e[1].sz);
    MapVert *vb = e[2].sz ? (MapVert *)memalign(16, e[2].sz) : NULL;
    int ok = tb && (!e[2].sz || vb);
    if (ok) { fseek(fp, (long)e[1].off, SEEK_SET); ok = fread(tb, 1, e[1].sz, fp) == e[1].sz; }
    if (ok && e[2].sz) { fseek(fp, (long)e[2].off, SEEK_SET); ok = fread(vb, 1, e[2].sz, fp) == e[2].sz; }
    fclose(fp);
    if (!ok) { free(tb); free(vb); return; }
    uint32_t n = e[2].sz / (uint32_t)sizeof(MapVert);
    for (uint32_t i = 0; i < n; ++i) vb[i].col = tint;
    *tex = tb; *verts = vb; *vc = n;
}
static void wp_apply_morph(WorldPlayer *wp) {
    if (!wp->fv || !wp->head_vc) return;
    FILE *fp = fopen("assets/face_morph.ppak", "rb");
    if (!fp) return;
    uint32_t h[4]; PpakEnt e[3];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 3u || fread(e, sizeof(PpakEnt), 3, fp) != 3) { fclose(fp); return; }
    uint32_t meta[2] = { 0u, 0u };
    fseek(fp, (long)e[0].off, SEEK_SET);
    if (fread(meta, 4, 2, fp) != 2 || meta[0] != wp->head_vc || meta[1] < 6u) { fclose(fp); return; }
    float *base = (float *)memalign(16, e[1].sz);
    float *deltas = (float *)memalign(16, e[2].sz);
    int ok = base && deltas;
    if (ok) { fseek(fp, (long)e[1].off, SEEK_SET); ok = fread(base, 1, e[1].sz, fp) == e[1].sz; }
    if (ok) { fseek(fp, (long)e[2].off, SEEK_SET); ok = fread(deltas, 1, e[2].sz, fp) == e[2].sz; }
    fclose(fp);
    if (ok) {
        uint32_t n = meta[0];
        for (uint32_t i = 0; i < n; ++i) {
            float x = base[i * 3u + 0u], y = base[i * 3u + 1u], z = base[i * 3u + 2u];
            for (uint32_t k = 0; k < 6u; ++k) {
                float w = (float)g_player.morph_w[k] / 100.0f;
                uint32_t di = (k * n + i) * 3u;
                x += w * deltas[di + 0u]; y += w * deltas[di + 1u]; z += w * deltas[di + 2u];
            }
            wp->fv[i].x = x; wp->fv[i].y = y; wp->fv[i].z = z;
        }
    }
    free(base); free(deltas);
}
static void wp_load(WorldPlayer *wp) {
    memset(wp, 0, sizeof(*wp));
    char g = g_player.gender ? 'f' : 'm';
    int ci = (g_player.cls_idx >= 0 && g_player.cls_idx < 10) ? g_player.cls_idx : 0;
    int hi = (g_player.hair_idx >= 1 && g_player.hair_idx <= 7) ? g_player.hair_idx : 1;
    uint32_t skin = wp_abgr(g_player.tune[0] ? g_player.tune[0] : 245, g_player.tune[1] ? g_player.tune[1] : 240, g_player.tune[2] ? g_player.tune[2] : 235);
    uint32_t hair = wp_abgr(g_player.tune[3] ? g_player.tune[3] : 120, g_player.tune[4] ? g_player.tune[4] : 105, g_player.tune[5] ? g_player.tune[5] : 95);
    char path[48];
    snprintf(path, sizeof(path), "assets/face_%c.ppak", g);
    wp_load_3chunk(path, &wp->ft, &wp->fv, &wp->head_vc, skin);
    snprintf(path, sizeof(path), "assets/class_%c%d.ppak", g, ci);
    wp_load_3chunk(path, &wp->at, &wp->av, &wp->armor_vc, 0xFFFFFFFFu);
    skin_load(&wp->skin, g, ci);
    snprintf(path, sizeof(path), "assets/wpn_%d.ppak", ci);
    skin_load_path(&wp->wpn, path);
    snprintf(path, sizeof(path), "assets/hair_%c%d.ppak", g, hi);
    wp_load_3chunk(path, &wp->ht, &wp->hv, &wp->hair_vc, hair);
    wp_apply_morph(wp);
}
static int wp_snap_ground(const MapVert *verts, uint32_t total_vc, float px, float pz, float cur_y, float *out_y) {
    int found = 0; float best_y = -1e9f; float max_step_y = cur_y + 1.6f;
    for (uint32_t i = 0; i + 2u < total_vc; i += 3u) {
        const MapVert *a = &verts[i], *b = &verts[i + 1u], *c = &verts[i + 2u];
        float minx = a->x < b->x ? (a->x < c->x ? a->x : c->x) : (b->x < c->x ? b->x : c->x);
        float maxx = a->x > b->x ? (a->x > c->x ? a->x : c->x) : (b->x > c->x ? b->x : c->x);
        if (px < minx || px > maxx) continue;
        float minz = a->z < b->z ? (a->z < c->z ? a->z : c->z) : (b->z < c->z ? b->z : c->z);
        float maxz = a->z > b->z ? (a->z > c->z ? a->z : c->z) : (b->z > c->z ? b->z : c->z);
        if (pz < minz || pz > maxz) continue;
        float v0x = c->x - a->x, v0z = c->z - a->z;
        float v1x = b->x - a->x, v1z = b->z - a->z;
        float v2x = px - a->x,   v2z = pz - a->z;
        float denom = v0x * v1z - v1x * v0z;
        if (fabsf(denom) < 1e-5f) continue;
        float inv = 1.0f / denom;
        float u = (v2x * v1z - v1x * v2z) * inv;
        float v = (v0x * v2z - v2x * v0z) * inv;
        if (u >= -0.01f && v >= -0.01f && (u + v) <= 1.01f) {
            float hy = a->y + u * (c->y - a->y) + v * (b->y - a->y);
            if (hy <= max_step_y && hy > best_y) { best_y = hy; found = 1; }
        }
    }
    if (found) *out_y = best_y;
    return found;
}
static void q_rot(const float *q, float x, float y, float z, float *ox, float *oy, float *oz) {
    float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    float tx = 2.0f * (qy * z - qz * y);
    float ty = 2.0f * (qz * x - qx * z);
    float tz = 2.0f * (qx * y - qy * x);
    *ox = x + qw * tx + (qy * tz - qz * ty);
    *oy = y + qw * ty + (qz * tx - qx * tz);
    *oz = z + qw * tz + (qx * ty - qy * tx);
}
static void skin_load(SkinnedArmor *sa, char g, int ci) {
    char path[48];
    snprintf(path, sizeof(path), "assets/skin_%c%d.ppak", g, ci);
    skin_load_path(sa, path);
}
static void skin_load_path(SkinnedArmor *sa, const char *path) {
    memset(sa, 0, sizeof(*sa));
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    uint32_t h[4]; PpakEnt e[5];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 5u || fread(e, sizeof(PpakEnt), 5, fp) != 5) { fclose(fp); return; }
    fseek(fp, (long)e[0].off, SEEK_SET);
    if (fread(sa->part_vc, 4, 3, fp) != 3) { fclose(fp); return; }
    for (int k = 0; k < 3; ++k) {
        sa->ptex[k] = (uint8_t *)memalign(16, e[k + 1].sz);
        fseek(fp, (long)e[k + 1].off, SEEK_SET);
        if (!sa->ptex[k] || fread(sa->ptex[k], 1, e[k + 1].sz, fp) != e[k + 1].sz) { fclose(fp); return; }
    }
    uint32_t n = e[4].sz / (uint32_t)sizeof(SkinVert);
    sa->rest = n ? (SkinVert *)memalign(16, e[4].sz) : NULL;
    sa->posed = n ? (MapVert *)memalign(16, (size_t)n * sizeof(MapVert)) : NULL;
    fseek(fp, (long)e[4].off, SEEK_SET);
    if (sa->rest && sa->posed && fread(sa->rest, 1, e[4].sz, fp) == e[4].sz) {
        sa->total_vc = n;
        for (uint32_t i = 0; i < n; ++i) {
            sa->posed[i] = (MapVert){ sa->rest[i].u, sa->rest[i].v, 0xFFFFFFFFu, sa->rest[i].x, sa->rest[i].y, sa->rest[i].z };
        }
    }
    fclose(fp);
}
static void skin_pose_and_draw(SkinnedArmor *sa, const AnimBank *ab, uint32_t cid, float t) {
    if (!sa->total_vc || !sa->posed) return;
    if (ab && ab->samples && cid < ab->nclips) {
        const AnimClip *c = &ab->clips[cid];
        if (c->count && c->bones) {
            float dur = (c->dur > 0.01f) ? c->dur : 1.0f;
            float ft = (fmodf(t, dur) / dur) * (float)c->count;
            uint32_t f0 = (uint32_t)ft;
            if (f0 >= c->count) f0 = c->count - 1u;
            uint32_t f1 = (f0 + 1u) % c->count;
            float alpha = ft - (float)f0;
            int qalpha = (int)(alpha * 8.0f);
            static const SkinnedArmor *s_last_sa = NULL;
            static uint32_t s_last_cid = 0xFFFFFFFFu, s_last_f0 = 0xFFFFFFFFu;
            static int s_last_qa = -1;
            if (sa != s_last_sa || cid != s_last_cid || f0 != s_last_f0 || qalpha != s_last_qa) {
                s_last_sa = sa; s_last_cid = cid; s_last_f0 = f0; s_last_qa = qalpha;
                alpha = (float)qalpha * 0.125f;
            const float *p0 = &ab->samples[(c->first + f0) * c->bones * 12u];
            const float *p1 = &ab->samples[(c->first + f1) * c->bones * 12u];
            uint32_t nb = (c->bones < 96u) ? c->bones : 96u;
            float bm[96u * 12u];
            for (uint32_t bi = 0; bi < nb * 12u; ++bi) bm[bi] = p0[bi] + (p1[bi] - p0[bi]) * alpha;
            for (uint32_t i = 0; i < sa->total_vc; ++i) {
                const SkinVert *rv = &sa->rest[i];
                float x = rv->x, y = rv->y, z = rv->z;
                float ox = 0.0f, oy = 0.0f, oz = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    float w = rv->bw[k];
                    if (w <= 0.0001f) continue;
                    uint32_t bi = (rv->bi[k] < nb) ? (uint32_t)rv->bi[k] : 0u;
                    const float *m = &bm[bi * 12u];
                    ox += w * (m[0] * x + m[1] * y + m[2] * z + m[3]);
                    oy += w * (m[4] * x + m[5] * y + m[6] * z + m[7]);
                    oz += w * (m[8] * x + m[9] * y + m[10] * z + m[11]);
                }
                sa->posed[i].x = ox; sa->posed[i].y = oy; sa->posed[i].z = oz;
            }
            sceKernelDcacheWritebackRange(sa->posed, sa->total_vc * sizeof(*sa->posed));
            }
        }
    }
    uint32_t off = 0u;
    for (int k = 0; k < 3; ++k) {
        uint32_t cnt = sa->part_vc[k];
        if (cnt && sa->ptex[k] && off + cnt <= sa->total_vc) {
            sceGuTexImage(0, 128, 128, 128, sa->ptex[k]);
            sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)cnt, 0, sa->posed + off);
        }
        off += cnt;
    }
}
static void wp_draw_bone_part(const AnimBank *ab, uint32_t cid, float anim_t, uint32_t bi,
                              float px, float py, float pz, float yaw,
                              const void *tex, const void *verts, uint32_t vc, uint32_t voff) {
    if (!vc || !tex || !verts) return;
    ScePspFVector3 tr = { px, py, pz };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumTranslate(&tr); sceGumRotateY(yaw);
    if (ab && ab->samples && cid < ab->nclips && bi < ab->clips[cid].bones && ab->clips[cid].count) {
        const AnimClip *c = &ab->clips[cid];
        float dur = (c->dur > 0.01f) ? c->dur : 1.0f;
        float ft = (fmodf(anim_t, dur) / dur) * (float)c->count;
        uint32_t f0 = (uint32_t)ft; if (f0 >= c->count) f0 = c->count - 1u;
        uint32_t f1 = (f0 + 1u) % c->count;
        float a = ft - (float)f0;
        const float *m0 = &ab->samples[((c->first + f0) * c->bones + bi) * 12u];
        const float *m1 = &ab->samples[((c->first + f1) * c->bones + bi) * 12u];
        ScePspFMatrix4 hm;
        hm.x.x = m0[0] + (m1[0] - m0[0]) * a; hm.y.x = m0[1] + (m1[1] - m0[1]) * a; hm.z.x = m0[2]  + (m1[2]  - m0[2])  * a; hm.w.x = m0[3]  + (m1[3]  - m0[3])  * a;
        hm.x.y = m0[4] + (m1[4] - m0[4]) * a; hm.y.y = m0[5] + (m1[5] - m0[5]) * a; hm.z.y = m0[6]  + (m1[6]  - m0[6])  * a; hm.w.y = m0[7]  + (m1[7]  - m0[7])  * a;
        hm.x.z = m0[8] + (m1[8] - m0[8]) * a; hm.y.z = m0[9] + (m1[9] - m0[9]) * a; hm.z.z = m0[10] + (m1[10] - m0[10]) * a; hm.w.z = m0[11] + (m1[11] - m0[11]) * a;
        hm.x.w = 0.0f; hm.y.w = 0.0f; hm.z.w = 0.0f; hm.w.w = 1.0f;
        sceGumMultMatrix(&hm);
    }
    sceGumUpdateMatrix();
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 128, 128, 128, tex);
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)vc, 0, (const uint8_t *)verts + voff * 24u);
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix();
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
}

static void wp_draw(const WorldPlayer *wp, const AnimBank *ab, uint32_t cid, float px, float py, float pz, float yaw, float anim_t, float move_amt) {
    float roy = 0.0f, rpitch = 0.0f, rroll = 0.0f;
    anim_sample_root(ab, cid, anim_t, &roy, &rpitch, &rroll);
    float breath = sinf(anim_t * 2.2f) * 0.012f * (1.0f - move_amt);
    float bob = fabsf(sinf(anim_t * 8.5f)) * 0.055f * move_amt;
    float sway = sinf(anim_t * 4.25f) * 0.045f * move_amt;
    float lean = -0.09f * move_amt + rpitch;
    uint32_t head_bi = 58u;
    ScePspFVector3 tr_h = { px, py, pz };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumTranslate(&tr_h); sceGumRotateY(yaw);
    if (ab && ab->samples && cid < ab->nclips && head_bi < ab->clips[cid].bones && ab->clips[cid].count) {
        const AnimClip *hc = &ab->clips[cid];
        float hdur = (hc->dur > 0.01f) ? hc->dur : 1.0f;
        float hft = (fmodf(anim_t, hdur) / hdur) * (float)hc->count;
        uint32_t hf0 = (uint32_t)hft;
        if (hf0 >= hc->count) hf0 = hc->count - 1u;
        uint32_t hf1 = (hf0 + 1u) % hc->count;
        float ha = (float)((int)((hft - (float)hf0) * 8.0f)) * 0.125f;
        const float *a = &ab->samples[((hc->first + hf0) * hc->bones + head_bi) * 12u];
        const float *b = &ab->samples[((hc->first + hf1) * hc->bones + head_bi) * 12u];
        ScePspFMatrix4 hm;
        hm.x.x = a[0] + (b[0] - a[0]) * ha; hm.x.y = a[4] + (b[4] - a[4]) * ha; hm.x.z = a[8]  + (b[8]  - a[8])  * ha;
        hm.y.x = a[1] + (b[1] - a[1]) * ha; hm.y.y = a[5] + (b[5] - a[5]) * ha; hm.y.z = a[9]  + (b[9]  - a[9])  * ha;
        hm.z.x = a[2] + (b[2] - a[2]) * ha; hm.z.y = a[6] + (b[6] - a[6]) * ha; hm.z.z = a[10] + (b[10] - a[10]) * ha;
        hm.w.x = a[3] + (b[3] - a[3]) * ha; hm.w.y = a[7] + (b[7] - a[7]) * ha; hm.w.z = a[11] + (b[11] - a[11]) * ha;
        hm.x.w = 0.0f; hm.y.w = 0.0f; hm.z.w = 0.0f; hm.w.w = 1.0f;
        sceGumMultMatrix(&hm);
    }
    sceGumUpdateMatrix();
    if (wp->head_vc && wp->ft && wp->fv) {
        sceGuTexImage(0, 256, 256, 256, wp->ft);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)wp->head_vc, 0, wp->fv);
    }
    if (wp->hair_vc && wp->ht && wp->hv) {
        sceGuEnable(GU_ALPHA_TEST); sceGuAlphaFunc(GU_GREATER, 0x40, 0xFF);
        sceGuTexImage(0, 256, 256, 256, wp->ht);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)wp->hair_vc, 0, wp->hv);
        sceGuDisable(GU_ALPHA_TEST);
    }
    ScePspFVector3 tr = { px, py + breath + bob + roy, pz };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumTranslate(&tr); sceGumRotateY(yaw + sway); sceGumRotateX(lean); sceGumRotateZ(rroll); sceGumUpdateMatrix();
    if (0 && wp->head_vc && wp->ft && wp->fv) {
        sceGuTexImage(0, 256, 256, 256, wp->ft);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)wp->head_vc, 0, wp->fv);
    }
    if (wp->skin.total_vc) {
        skin_pose_and_draw((SkinnedArmor *)&wp->skin, ab, cid, anim_t);
        skin_pose_and_draw((SkinnedArmor *)&wp->wpn, ab, cid, anim_t);
    } else if (wp->armor_vc && wp->at && wp->av) {
        sceGuTexImage(0, 256, 256, 256, wp->at);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)wp->armor_vc, 0, wp->av);
    }
    if (0 && wp->hair_vc && wp->ht && wp->hv) {
        sceGuEnable(GU_ALPHA_TEST); sceGuAlphaFunc(GU_GREATER, 0x40, 0xFF);
        sceGuTexImage(0, 256, 256, 256, wp->ht);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)wp->hair_vc, 0, wp->hv);
        sceGuDisable(GU_ALPHA_TEST);
    }
}
static void wp_free(WorldPlayer *wp) {
    free(wp->ft); free(wp->fv); free(wp->at); free(wp->av); free(wp->ht); free(wp->hv); free(wp->skin.ptex[0]); free(wp->skin.ptex[1]); free(wp->skin.ptex[2]); free(wp->skin.rest); free(wp->skin.posed);
}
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
        if (i >= 20u && (pr & (PSP_CTRL_START | PSP_CTRL_CROSS))) break;
        uint16_t *fbuf = fbufs[i & 1u];
        if (fread(fbuf, 1, fsz, fp) != fsz) break;
        g_quad[0] = (MapVert){ 0.0f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f, 0.0f };
        g_quad[1] = (MapVert){ (float)w, (float)ht, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
        sceKernelDcacheWritebackAll();
        for (int r = 0; r < 4 && g_active; ++r) {
            sceGuStart(GU_DIRECT, g_title_list);
            sceGuDisable(GU_FOG);
        sceGuDisable(GU_DEPTH_TEST);
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(GU_PSM_5650, 0, 0, 0);
            sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
            sceGuTexImage(0, 256, 256, 256, fbuf);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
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
typedef struct { float dx, dy, dw, dh, u0, v0, u1, v1; uint32_t page; } HudWidget;
typedef struct { uint32_t count; HudWidget *items; uint8_t *atlas; } HudPack;
static MapVert __attribute__((aligned(16))) g_hud_q[256];
static HudPack *hud_load_atlas(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    uint32_t h[4]; PpakEnt e[2];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 2u || fread(e, sizeof(PpakEnt), 2, fp) != 2) { fclose(fp); return NULL; }
    HudPack *hp = (HudPack *)calloc(1, sizeof(HudPack));
    uint32_t cnt = e[0].sz / (uint32_t)sizeof(HudWidget);
    HudWidget *items = cnt ? (HudWidget *)memalign(16, e[0].sz) : NULL;
    uint8_t *atlas = (uint8_t *)memalign(16, e[1].sz);
    int ok = hp && atlas && (!cnt || items);
    if (ok && cnt) { fseek(fp, (long)e[0].off, SEEK_SET); ok = fread(items, 1, e[0].sz, fp) == e[0].sz; }
    if (ok) { fseek(fp, (long)e[1].off, SEEK_SET); ok = fread(atlas, 1, e[1].sz, fp) == e[1].sz; }
    fclose(fp);
    if (!ok) { free(items); free(atlas); free(hp); return NULL; }
    hp->count = cnt; hp->items = items; hp->atlas = atlas;
    return hp;
}
static void hud_push(int *n, float u0, float v0, float u1, float v1, uint32_t col, float x, float y, float w, float h) {
    if (*n + 2 > 256 || w <= 0.0f || h <= 0.0f) return;
    g_hud_q[(*n)++] = (MapVert){ u0, v0, col, x, y, 0.0f };
    g_hud_q[(*n)++] = (MapVert){ u1, v1, col, x + w, y + h, 0.0f };
}
static void hud_draw(const HudPack *hp, const char *cls_name) {
    (void)cls_name;
    if (!hp || !hp->atlas) return;
    int n = 0;
    for (uint32_t i = 0; i < hp->count; ++i) {
        const HudWidget *w = &hp->items[i];
        hud_push(&n, w->u0, w->v0, w->u1, w->v1, 0xFFFFFFFFu, w->dx, w->dy, w->dw, w->dh);
    }
    float hp_f = (g_player.max_hp > 0) ? ((float)g_player.hp / (float)g_player.max_hp) : 1.0f;
    float mp_f = (g_player.max_mp > 0) ? ((float)g_player.mp / (float)g_player.max_mp) : 1.0f;
    float st_f = (g_player.max_st > 0) ? ((float)g_player.st / (float)g_player.max_st) : 1.0f;
    if (hp_f < 0.0f) hp_f = 0.0f; if (hp_f > 1.0f) hp_f = 1.0f;
    if (mp_f < 0.0f) mp_f = 0.0f; if (mp_f > 1.0f) mp_f = 1.0f;
    if (st_f < 0.0f) st_f = 0.0f; if (st_f > 1.0f) st_f = 1.0f;
    hud_push(&n, 501.0f, 501.0f, 507.0f, 507.0f, 0xFF3A348Eu, 39.0f, 13.0f, 124.0f * hp_f, 3.5f);
    hud_push(&n, 501.0f, 501.0f, 507.0f, 507.0f, 0xFF8C6244u, 39.0f, 21.0f,  94.0f * mp_f, 2.5f);
    hud_push(&n, 501.0f, 501.0f, 507.0f, 507.0f, 0xFF4A784Eu, 39.0f, 28.0f, 102.0f * st_f, 3.0f);
    if (!n) return;
    sceKernelDcacheWritebackAll();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexImage(0, 512, 512, 512, hp->atlas);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, g_hud_q);
    dsfont_draw(454.0f, 249.0f, 0.30f, 0xFFE6DCC8u, "0");
}
typedef struct { uint32_t blk, kind, id; float x, y, z, yaw; } TutSpawn;
typedef struct { uint32_t kind, id; float x, y, z; int hp, max_hp; } LiveEnt;
static uint32_t g_tut_souls = 0u;
typedef struct { uint32_t vc; MapVert *v; } Pmesh;
static Pmesh load_pmesh(const char *path) {
    Pmesh m = { 0u, NULL };
    FILE *fp = fopen(path, "rb");
    if (!fp) return m;
    if (fread(&m.vc, 4, 1, fp) == 1 && m.vc > 0u) {
        m.v = (MapVert *)memalign(16, (size_t)m.vc * sizeof(MapVert));
        if (!m.v || fread(m.v, sizeof(MapVert), m.vc, fp) != m.vc) { free(m.v); m.v = NULL; m.vc = 0u; }
    }
    fclose(fp);
    return m;
}
static int run_map_block(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    uint32_t h[4]; PpakEnt ent[4];
    if (fread(h, 4, 4, fp) != 4 || h[0] != 0x4B415050u || h[2] < 4u) { fclose(fp); return 0; }
    if (fread(ent, sizeof(PpakEnt), 4, fp) != 4) { fclose(fp); return 0; }
    uint32_t meta[2] = { 0u, 0u };
    fseek(fp, (long)ent[0].off, SEEK_SET);
    if (fread(meta, 4, 2, fp) != 2) { fclose(fp); return 0; }
    uint8_t  *texs    = ent[1].sz ? (uint8_t  *)memalign(16, ent[1].sz) : NULL;
    MapBatch *batches = ent[2].sz ? (MapBatch *)memalign(16, ent[2].sz) : NULL;
    MapVert  *verts   = ent[3].sz ? (MapVert  *)memalign(16, ent[3].sz) : NULL;
    BatchBound *bounds = meta[1] ? (BatchBound *)calloc(meta[1], sizeof(BatchBound)) : NULL;
    int ok = texs && batches && verts;
    if (ok) { fseek(fp, (long)ent[1].off, SEEK_SET); ok = fread(texs, 1, ent[1].sz, fp) == ent[1].sz; }
    if (ok) { fseek(fp, (long)ent[2].off, SEEK_SET); ok = fread(batches, 1, ent[2].sz, fp) == ent[2].sz; }
    if (ok) { fseek(fp, (long)ent[3].off, SEEK_SET); ok = fread(verts, 1, ent[3].sz, fp) == ent[3].sz; }
    fclose(fp);
    if (!ok) { free(texs); free(batches); free(verts); return 0; }
    static const char *kClsNames[10] = { "Soldier", "Knight", "Hunter", "Priest", "Magician", "Wanderer", "Barbarian", "Thief", "Temple Knight", "Royalty" };
    int ci = (g_player.cls_idx >= 0 && g_player.cls_idx < 10) ? g_player.cls_idx : 0;
    float move_spd = 0.28f + (float)g_player.stats[4] * 0.008f;
    AnimBank ab; anim_load(&ab, "assets/c0000_anim.ppak");
    HudPack *hud_atlas = hud_load_atlas("assets/hud_ui.ppak");
    WorldPlayer wp; wp_load(&wp);
    int cur_blk = (strstr(path, "m08_02") != NULL) ? 2 : ((strstr(path, "m08_01") != NULL) ? 1 : 0);
    Pmesh m_2000 = load_pmesh("assets/enemy_2000.pmesh");
    Pmesh m_1030 = load_pmesh("assets/enemy_1030.pmesh");
    Pmesh m_6050 = load_pmesh("assets/enemy_6050.pmesh");
    static LiveEnt g_ents[128];
    int g_ent_n = 0, hit_this_swing = 0;
    {
        FILE *sfp = fopen("assets/tutorial_spawns.bin", "rb");
        if (sfp) {
            uint32_t cnt = 0u;
            if (fread(&cnt, 4, 1, sfp) == 1) {
                for (uint32_t i = 0; i < cnt && g_ent_n < 128; ++i) {
                    TutSpawn ts;
                    if (fread(&ts, sizeof(ts), 1, sfp) != 1) break;
                    if ((int)ts.blk == cur_blk) {
                        int mhp = (ts.id >= 6000u) ? 450 : ((ts.id >= 1000u && ts.kind == 0u) ? 120 : 80);
                        g_ents[g_ent_n++] = (LiveEnt){ ts.kind, ts.id, ts.x, ts.y, ts.z, mhp, mhp };
                    }
                }
            }
            fclose(sfp);
        }
    }

    uint32_t total_vc = ent[3].sz / (uint32_t)sizeof(MapVert);
    int is_m08_00 = (strstr(path, "m08_00") != NULL);
    float px = is_m08_00 ? -16.02f : verts[0].x;
    float py = is_m08_00 ? 1.46f : verts[0].y;
    float pz = is_m08_00 ? 41.24f : verts[0].z;
    static int g_did_fog_intro = 0;
    float fog_intro_t = 0.0f; (void)g_did_fog_intro;
    g_did_fog_intro = 1;
    static float g_intro_cam[1167 * 7];
    static uint32_t g_intro_cam_n = 0u;
    static FILE *g_intro_fp = NULL;
    static int g_intro_ch = -1;
    static int16_t __attribute__((aligned(16))) g_intro_buf[1024 * 2];
    if (fog_intro_t > 0.0f) {
        FILE *cfp = fopen("assets/scn080000_cam.bin", "rb");
        if (cfp) {
            if (fread(&g_intro_cam_n, 4, 1, cfp) == 1 && g_intro_cam_n > 0u) {
                if (g_intro_cam_n > 1167u) g_intro_cam_n = 1167u;
                (void)fread(g_intro_cam, 28, g_intro_cam_n, cfp);
            }
            fclose(cfp);
        }
        g_intro_fp = fopen("assets/intro_voice.pcm", "rb");
        if (g_intro_fp) g_intro_ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO);
    }
    float char_yaw = 0.0f, roll_yaw = 0.0f, cam_yaw = 0.0f, cam_pitch = 0.22f, anim_t = 0.0f, act_timer = 0.0f, act_dur = 0.567f;
    float lock_x = px, lock_y = py + 1.3f, lock_z = pz - 8.0f;
    int locked = 0, blocking = 0;
    uint32_t act_clip = 0u;
    (void)wp_snap_ground(verts, total_vc, px, pz, py + 2.0f, &py);
    if (bounds) {
        for (uint32_t b = 0; b < meta[1]; ++b) {
            const MapBatch *mb = &batches[b];
            if (!mb->count) continue;
            float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
            uint32_t step = (mb->count > 300u) ? (mb->count / 150u) : 1u;
            for (uint32_t k = 0; k < mb->count; k += step) {
                const MapVert *v = &verts[mb->first_v + k];
                if (v->x < x0) x0 = v->x; if (v->x > x1) x1 = v->x;
                if (v->z < z0) z0 = v->z; if (v->z > z1) z1 = v->z;
            }
            bounds[b].cx = 0.5f * (x0 + x1);
            bounds[b].cz = 0.5f * (z0 + z1);
            float dx = 0.5f * (x1 - x0), dz = 0.5f * (z1 - z0);
            bounds[b].rad = sqrtf(dx * dx + dz * dz) + 4.0f;
        }
    }
    sceKernelDcacheWritebackAll();
    int next_blk = 0;
    SceCtrlData pad; sceCtrlReadBufferPositive(&pad, 1);
    uint32_t prev = pad.Buttons;
    scePowerSetClockFrequency(333, 333, 166);
    while (g_active) {
        sceCtrlReadBufferPositive(&pad, 1);
        uint32_t pr = pad.Buttons & ~prev; prev = pad.Buttons;
        if (pz < -52.0f || ((pad.Buttons & PSP_CTRL_RTRIGGER) && (pr & PSP_CTRL_START))) {
            next_blk = 1;
            break;
        }
        if (pr & PSP_CTRL_START) { sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix(); break; }
        if (pr & PSP_CTRL_SELECT) {
            locked = !locked;
            if (locked) {
                float best_d2 = 324.0f;
                lock_x = px - sinf(cam_yaw) * 6.0f; lock_y = py + 1.2f; lock_z = pz - cosf(cam_yaw) * 6.0f;
                for (int ei = 0; ei < g_ent_n; ++ei) {
                    if (g_ents[ei].kind != 0u || g_ents[ei].hp <= 0) continue;
                    float ex = g_ents[ei].x - px, ez = g_ents[ei].z - pz;
                    float d2 = ex * ex + ez * ez;
                    if (d2 < best_d2) { best_d2 = d2; lock_x = g_ents[ei].x; lock_y = g_ents[ei].y + 1.2f; lock_z = g_ents[ei].z; }
                }
            }
        }
        static float circle_hold = 0.0f;
        if (pad.Buttons & PSP_CTRL_CIRCLE) circle_hold += 0.0333f; else circle_hold = 0.0f;
        int sprinting = (circle_hold > 0.18f && act_clip != 3u && act_clip != 4u);
        if (sprinting && act_clip == 2u) act_timer = 0.0f;
        float nx = ((float)pad.Lx - 128.0f) / 128.0f;
        float ny = ((float)pad.Ly - 128.0f) / 128.0f;
        if ((pr & PSP_CTRL_CIRCLE) && act_timer <= 0.0f && ab.nclips > 2u) {
            uint32_t rclip = 2u;
            if (locked && ab.nclips > 9u) {
                if (fabsf(nx) > fabsf(ny)) rclip = (nx < 0.0f) ? 9u : 8u;
                else if (ny > 0.25f) rclip = 7u;
            }
            act_clip = rclip;
            act_dur = (ab.clips[2].dur > 0.05f) ? ab.clips[2].dur : 0.567f;
            act_timer = act_dur;
            roll_yaw = char_yaw;
            if (g_player.st >= 18) g_player.st -= 18;
        }
        if ((pr & PSP_CTRL_RTRIGGER) && act_timer <= 0.0f) {
            act_clip = 4u;
            act_dur = (ab.nclips > 4u && ab.clips[4].dur > 0.05f) ? ab.clips[4].dur : 0.45f;
            act_timer = act_dur;
            if (g_player.st >= 12) g_player.st -= 12;
        }
        blocking = (pad.Buttons & PSP_CTRL_LTRIGGER) ? 1 : 0;
        if (!blocking && g_player.st < g_player.max_st) g_player.st += 1;
        if (act_timer > 0.0f) {
            if (act_clip == 2u) {
                float u = 1.0f - (act_timer / act_dur);
                if (u >= 0.06f && u <= 0.90f) {
                    px -= sinf(roll_yaw) * 0.15f;
                    pz -= cosf(roll_yaw) * 0.15f;
                    float gy = py;
                    if (wp_snap_ground(verts, total_vc, px, pz, py, &gy)) py = gy;
                }
            }
            act_timer -= 1.0f / 60.0f;
            if (act_timer <= 0.0f) act_clip = 0u;
        }
        if (locked) {
            cam_yaw = atan2f(px - lock_x, pz - lock_z);
            char_yaw = cam_yaw;
        } else {
            if (pad.Buttons & PSP_CTRL_LEFT)  cam_yaw += 0.045f;
            if (pad.Buttons & PSP_CTRL_RIGHT) cam_yaw -= 0.045f;
            if (pad.Buttons & PSP_CTRL_UP)    cam_pitch += 0.03f;
            if (pad.Buttons & PSP_CTRL_DOWN)  cam_pitch -= 0.03f;
            if (cam_pitch < -0.45f) cam_pitch = -0.45f;
            if (cam_pitch >  0.85f) cam_pitch =  0.85f;
        }
        anim_t += 1.0f / 60.0f;
        float ax = ((float)pad.Lx - 128.0f) / 128.0f;
        float ay = ((float)pad.Ly - 128.0f) / 128.0f;
        float move_amt = 0.0f;
        if (fabsf(ax) > 0.2f || fabsf(ay) > 0.2f) {
            float mag = sqrtf(ax * ax + ay * ay);
            move_amt = (mag > 1.0f) ? 1.0f : mag;
            float spd = blocking ? (move_spd * 0.55f) : move_spd;
            float s = sinf(cam_yaw), c = cosf(cam_yaw);
            float dx = (ay * s + ax * c) * spd;
            float dz = (ay * c - ax * s) * spd;
            px += (sprinting ? 1.55f : 1.0f) * dx; pz += (sprinting ? 1.55f : 1.0f) * dz;
            if (!locked) char_yaw = atan2f(-dx, -dz);
            float gy = py;
            if (wp_snap_ground(verts, total_vc, px, pz, py, &gy)) py = gy;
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
        sceGuEnable(GU_FOG);
        sceGuFog(16.0f, 36.0f, 0xFF1A1614u);
        sceGuClearColor(0xFF1A1614u); sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
        sceGumPerspective(55.0f, 480.0f / 272.0f, 0.3f, 55.0f);
        float cdist = 2.72f * cosf(cam_pitch);
        ScePspFVector3 eye = { px + sinf(cam_yaw) * cdist, py + 1.35f + 2.72f * sinf(cam_pitch), pz + cosf(cam_yaw) * cdist };
        ScePspFVector3 tgt = locked ? (ScePspFVector3){ lock_x, lock_y, lock_z } : (ScePspFVector3){ px - sinf(cam_yaw) * 1.2f, py + 1.35f, pz - cosf(cam_yaw) * 1.2f };
        ScePspFVector3 up  = { 0.0f, 1.0f, 0.0f };
        if (fog_intro_t > 0.0f) {
            float prog = (12.0f - fog_intro_t) / 12.0f;
            eye = (ScePspFVector3){ px + 0.35f * sinf(prog * 3.14159f), py + 1.45f, pz + 2.9f };
            tgt = (ScePspFVector3){ px, py + 1.25f, pz - 4.0f };
        }
        sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity(); sceGumLookAt(&eye, &tgt, &up);
        sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix();
        uint32_t last_map_tex = 0xFFFFFFFFu;
        for (uint32_t b = 0; b < meta[1]; ++b) {
            const MapBatch *mb = &batches[b];
            if (!mb->count || mb->tex_idx >= meta[0]) continue;
            if (bounds) {
                float ddx = bounds[b].cx - px, ddz = bounds[b].cz - pz;
                float lim = 42.0f + bounds[b].rad;
                if (ddx * ddx + ddz * ddz > lim * lim) continue;
            }
            if (mb->tex_idx != last_map_tex) {
                last_map_tex = mb->tex_idx;
                sceGuTexImage(0, 128, 128, 128, texs + (size_t)mb->tex_idx * (128u * 128u * 4u));
            }
            sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)mb->count, 0, verts + mb->first_v);
        }
        uint32_t cur_clip = (act_timer > 0.0f) ? act_clip : ((move_amt > 0.01f) ? 1u : 0u);
        float draw_t = (act_timer > 0.0f) ? (act_dur - act_timer) : anim_t;
        float draw_yaw = (act_timer > 0.0f && act_clip == 2u) ? roll_yaw : char_yaw;
        uint32_t jog_clip = (ab.nclips > 5u) ? 5u : cur_clip;
        uint32_t sprint_clip = (ab.nclips > 6u) ? 6u : jog_clip;
        uint32_t lock_move_clip = 1u;
        if (locked && ab.nclips > 12u) {
            if (fabsf(nx) > fabsf(ny)) lock_move_clip = (nx < 0.0f) ? 12u : 11u;
            else if (ny > 0.25f) lock_move_clip = 10u;
        }
        uint32_t draw_clip = (sprinting && move_amt > 0.05f) ? sprint_clip : ((cur_clip == 1u) ? (locked ? lock_move_clip : jog_clip) : cur_clip);
        if (act_clip != 4u || act_timer <= 0.0f) hit_this_swing = 0;
        else if (!hit_this_swing) {
            float prog = (act_dur - act_timer) / ((act_dur > 0.01f) ? act_dur : 1.0f);
            if (prog >= 0.30f && prog <= 0.65f) {
                for (int ei = 0; ei < g_ent_n; ++ei) {
                    if (g_ents[ei].kind != 0u || g_ents[ei].hp <= 0) continue;
                    float ex = g_ents[ei].x - px, ez = g_ents[ei].z - pz;
                    if (ex * ex + ez * ez <= 7.84f) {
                        g_ents[ei].hp -= 40;
                        hit_this_swing = 1;
                        if (g_ents[ei].hp <= 0) g_tut_souls += (g_ents[ei].id >= 6000u) ? 1000 : 200;
                        break;
                    }
                }
            }
        }
        sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix();
        sceGuDisable(GU_TEXTURE_2D);
        for (int ei = 0; ei < g_ent_n; ++ei) {
            if (g_ents[ei].kind == 0u && g_ents[ei].hp <= 0) continue;
            float ex = g_ents[ei].x, ey = g_ents[ei].y, ez = g_ents[ei].z;
            if ((ex - px) * (ex - px) + (ez - pz) * (ez - pz) > 1600.0f) continue;
            float hw = (g_ents[ei].id >= 6000u) ? 0.9f : 0.35f;
            float hh = (g_ents[ei].id >= 6000u) ? 3.2f : ((g_ents[ei].kind == 0u) ? 1.75f : 1.1f);
            uint32_t col = (g_ents[ei].kind == 0u) ? 0xFF2828D8u : 0xFF48D888u;
            static MapVert __attribute__((aligned(16))) ev[6];
            ev[0] = (MapVert){ 0.0f, 0.0f, col, ex - hw, ey,      ez };
            ev[1] = (MapVert){ 1.0f, 0.0f, col, ex + hw, ey,      ez };
            ev[2] = (MapVert){ 1.0f, 1.0f, col, ex + hw, ey + hh, ez };
            ev[3] = ev[0]; ev[4] = ev[2];
            ev[5] = (MapVert){ 0.0f, 1.0f, col, ex - hw, ey + hh, ez };
            const Pmesh *em = (g_ents[ei].kind != 0u) ? NULL : ((g_ents[ei].id >= 6000u) ? &m_6050 : ((g_ents[ei].id == 1030u) ? &m_1030 : &m_2000));
            if (em && em->vc && em->v) {
                ScePspFVector3 etr = { ex, ey, ez };
                sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumTranslate(&etr); sceGumUpdateMatrix();
                sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (int)em->vc, 0, em->v);
                sceGumLoadIdentity(); sceGumUpdateMatrix();
            } else {
                sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, ev);
            }
        }
        sceGuEnable(GU_TEXTURE_2D);
        wp_draw(&wp, &ab, draw_clip, px, py, pz, draw_yaw, draw_t, blocking ? (move_amt * 0.5f) : (sprinting ? move_amt * 1.55f : move_amt));
        sceGuDisable(GU_DEPTH_TEST);
        hud_draw(hud_atlas, kClsNames[ci]);
        sceGuFinish(); sceGuSync(0, 0);
        sceDisplayWaitVblankStart(); sceGuSwapBuffers();
    }
    if (hud_atlas) { free(hud_atlas->items); free(hud_atlas->atlas); free(hud_atlas); } free(bounds); free(ab.samples); if (g_intro_fp) { fclose(g_intro_fp); g_intro_fp = NULL; }
    if (g_intro_ch >= 0) { sceAudioChRelease(g_intro_ch); g_intro_ch = -1; }
    free(m_2000.v); free(m_1030.v); free(m_6050.v);
    wp_free(&wp); free(texs); free(batches); free(verts);
    return next_blk;
}
void run_tutorial_map(void) {
    int blk = 0;
    while (g_active) {
        static const char *const k_tut_maps[3] = {
            "assets/m08_00_00_00.pmap",
            "assets/m08_01_00_00.pmap",
            "assets/m08_02_00_00.pmap"
        };
        const char *p = k_tut_maps[blk % 3];
        if (!run_map_block(p)) break;
        blk = (blk + 1) % 3;
    }
}
