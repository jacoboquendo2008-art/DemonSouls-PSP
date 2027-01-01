#include "des_engine.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>

#define DES_BUF_WIDTH  512
#define DES_SCR_WIDTH  480
#define DES_SCR_HEIGHT 272

static unsigned int __attribute__((aligned(16))) g_cmd_list[262144];
static void *g_fb0 = NULL;
static void *g_fb1 = NULL;
static void *g_zbuf = NULL;

/* Loaded from assets/map.bin (Claude despspport_convert.py mesh format) */
static DesVertex *g_map_verts = NULL;
static uint16_t  *g_map_indices = NULL;
static uint32_t   g_map_vcount = 0u;
static uint32_t   g_map_icount = 0u;

/* Loaded from assets/anim.bin (Claude despspport_convert.py <7f track format) */
static float    *g_anim_samples = NULL;
static uint32_t  g_anim_clips = 0u;
static uint32_t  g_anim_frames = 0u;
static uint32_t  g_anim_tracks = 0u;

static DesVertex __attribute__((aligned(16))) g_grid_verts[44];

static void build_reference_grid(void) {
    int idx = 0;
    for (int i = -5; i <= 5; ++i) {
        float c = (float)i * 2.0f;
        uint32_t col = (i == 0) ? 0xFF88A0C0u : 0xFF343C46u;
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col, c,      0.0f, -10.0f };
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col, c,      0.0f,  10.0f };
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col, -10.0f, 0.0f,  c     };
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col,  10.0f, 0.0f,  c     };
    }
}

static void load_des_mesh(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    DesMeshHeader hdr;
    if (fread(&hdr, sizeof(hdr), 1, fp) == 1 &&
        (hdr.magic == DESM_MAGIC || hdr.magic == DESC_MAGIC) &&
        hdr.vertex_count > 0u) {
        g_map_verts = (DesVertex *)memalign(16, (size_t)hdr.vertex_count * sizeof(DesVertex));
        if (g_map_verts && fread(g_map_verts, sizeof(DesVertex), hdr.vertex_count, fp) == hdr.vertex_count) {
            g_map_vcount = hdr.vertex_count;
            uint32_t tri_indices = hdr.tex_size; /* optional index count when non-zero */
            if (tri_indices > 0u) {
                g_map_indices = (uint16_t *)memalign(16, (size_t)tri_indices * sizeof(uint16_t));
                if (g_map_indices && fread(g_map_indices, sizeof(uint16_t), tri_indices, fp) == tri_indices) {
                    g_map_icount = tri_indices;
                } else {
                    free(g_map_indices);
                    g_map_indices = NULL;
                }
            }
            sceKernelDcacheWritebackAll();
        } else {
            free(g_map_verts);
            g_map_verts = NULL;
        }
    }
    fclose(fp);
}

static void load_des_anim(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    DesAnimHeader hdr;
    if (fread(&hdr, sizeof(hdr), 1, fp) == 1 &&
        hdr.magic == DESA_MAGIC &&
        hdr.frame_count > 0u &&
        hdr.vertex_count > 0u) {
        size_t total_floats = (size_t)hdr.frame_count * (size_t)hdr.vertex_count * 7u;
        g_anim_samples = (float *)malloc(total_floats * sizeof(float));
        if (g_anim_samples && fread(g_anim_samples, sizeof(float), total_floats, fp) == total_floats) {
            g_anim_clips  = hdr.clip_count;
            g_anim_frames = hdr.frame_count;
            g_anim_tracks = hdr.vertex_count;
        } else {
            free(g_anim_samples);
            g_anim_samples = NULL;
        }
    }
    fclose(fp);
}

int des_engine_init(void) {
    build_reference_grid();
    load_des_mesh("assets/map.bin");
    load_des_anim("assets/anim.bin");
    (void)g_anim_clips; (void)g_anim_frames; (void)g_anim_tracks;
    (void)g_anim_clips; (void)g_anim_frames; (void)g_anim_tracks;

    g_fb0  = guGetStaticVramBuffer(DES_BUF_WIDTH, DES_SCR_HEIGHT, GU_PSM_8888);
    g_fb1  = guGetStaticVramBuffer(DES_BUF_WIDTH, DES_SCR_HEIGHT, GU_PSM_8888);
    g_zbuf = guGetStaticVramBuffer(DES_BUF_WIDTH, DES_SCR_HEIGHT, GU_PSM_4444);

    sceGuInit();
    sceGuStart(GU_DIRECT, g_cmd_list);
    sceGuDrawBuffer(GU_PSM_8888, g_fb0, DES_BUF_WIDTH);
    sceGuDispBuffer(DES_SCR_WIDTH, DES_SCR_HEIGHT, g_fb1, DES_BUF_WIDTH);
    sceGuDepthBuffer(g_zbuf, DES_BUF_WIDTH);

    sceGuOffset(2048 - (DES_SCR_WIDTH / 2), 2048 - (DES_SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, DES_SCR_WIDTH, DES_SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, DES_SCR_WIDTH, DES_SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuDisable(GU_CULL_FACE);

    sceGuFog(12.0f, 44.0f, 0xFF101822u);
    sceGuEnable(GU_FOG);

    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    return 0;
}

void des_engine_shutdown(void) {
    free(g_map_verts);
    free(g_map_indices);
    free(g_anim_samples);
    sceGuTerm();
}

void des_engine_step(DesPlayerState *st, float dt) {
    SceCtrlData pad;
    sceCtrlReadBufferPositive(&pad, 1);

    unsigned int btns     = pad.Buttons;
    unsigned int pressed  = btns & ~st->prev_buttons;
    unsigned int released = ~btns & st->prev_buttons;
    st->prev_buttons = btns;

    if (btns & PSP_CTRL_LEFT)  st->cam_yaw += 2.1f * dt;
    if (btns & PSP_CTRL_RIGHT) st->cam_yaw -= 2.1f * dt;

    if (btns & PSP_CTRL_CIRCLE) {
        st->circle_hold++;
    } else {
        if ((released & PSP_CTRL_CIRCLE) && st->circle_hold > 0u && st->circle_hold < 12u && st->roll_frames <= 0) {
            st->roll_frames = 20;
        }
        st->circle_hold = 0u;
    }
    if ((pressed & PSP_CTRL_SQUARE) && st->item_frames <= 0 && st->roll_frames <= 0) {
        st->item_frames = 24;
    }
    if ((pressed & PSP_CTRL_RTRIGGER) && st->attack_frames <= 0 && st->roll_frames <= 0) {
        st->attack_frames = 18;
    }

    float ax = ((float)pad.Lx - 128.0f) / 128.0f;
    float ay = ((float)pad.Ly - 128.0f) / 128.0f;
    if (fabsf(ax) < 0.18f) ax = 0.0f;
    if (fabsf(ay) < 0.18f) ay = 0.0f;

    float fwd_x = sinf(st->cam_yaw);
    float fwd_z = cosf(st->cam_yaw);
    float rgt_x = cosf(st->cam_yaw);
    float rgt_z = -sinf(st->cam_yaw);

    float move_x = fwd_x * (-ay) + rgt_x * ax;
    float move_z = fwd_z * (-ay) + rgt_z * ax;
    float mag = sqrtf(move_x * move_x + move_z * move_z);

    if (st->roll_frames > 0) {
        st->x += sinf(st->facing_yaw) * 6.5f * dt;
        st->z += cosf(st->facing_yaw) * 6.5f * dt;
        st->roll_frames--;
    } else if (mag > 0.01f) {
        move_x /= mag;
        move_z /= mag;
        float speed = (st->circle_hold >= 12u) ? 5.6f : 3.2f;
        st->x += move_x * speed * dt;
        st->z += move_z * speed * dt;
        st->facing_yaw = atan2f(move_x, move_z);
    }

    if (st->item_frames > 0) st->item_frames--;
    if (st->attack_frames > 0) st->attack_frames--;
}

void des_engine_render(const DesPlayerState *st) {
    sceGuStart(GU_DIRECT, g_cmd_list);
    sceGuClearColor(0xFF101822u);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(56.0f, (float)DES_SCR_WIDTH / (float)DES_SCR_HEIGHT, 0.25f, 120.0f);

    ScePspFVector3 eye = {
        st->x - sinf(st->cam_yaw) * st->cam_dist,
        st->y + st->cam_height,
        st->z - cosf(st->cam_yaw) * st->cam_dist
    };
    ScePspFVector3 center = { st->x, st->y + 1.0f, st->z };
    ScePspFVector3 up     = { 0.0f, 1.0f, 0.0f };

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumLookAt(&eye, &center, &up);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGuDisable(GU_TEXTURE_2D);

    if (g_map_verts && g_map_indices && g_map_icount > 0u) {
        sceGuDrawArray(
            GU_TRIANGLES,
            GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D,
            (int)g_map_icount,
            g_map_indices,
            g_map_verts
        );
    } else if (g_map_verts && g_map_vcount > 0u) {
        sceGuDrawArray(
            GU_TRIANGLES,
            GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
            (int)g_map_vcount,
            0,
            g_map_verts
        );
    } else {
        sceGuDrawArray(
            GU_LINES,
            GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
            44,
            0,
            g_grid_verts
        );
    }

    uint32_t body_col = 0xFFD8D0C4u;
    if (st->roll_frames > 0)        body_col = 0xFF55CCFFu;
    else if (st->attack_frames > 0) body_col = 0xFF4455EEu;
    else if (st->item_frames > 0)   body_col = 0xFF55DD66u;

    DesVertex marker[6] = {
        { 0.0f, 0.0f, body_col,    -0.25f, 0.0f,  0.0f },
        { 0.0f, 0.0f, body_col,     0.25f, 0.0f,  0.0f },
        { 0.0f, 0.0f, body_col,     0.0f,  1.65f, 0.0f },
        { 0.0f, 0.0f, 0xFFE0B040u,  0.0f,  0.9f,  0.0f },
        { 0.0f, 0.0f, 0xFFE0B040u,  0.0f,  0.9f,  0.65f },
        { 0.0f, 0.0f, 0xFFE0B040u,  0.0f,  1.1f,  0.25f },
    };
    ScePspFVector3 pos = { st->x, st->y, st->z };
    sceGumTranslate(&pos);
    sceGumRotateY(st->facing_yaw);
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, marker);

    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}
