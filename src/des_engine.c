#include "des_engine.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <math.h>
#include <stdlib.h>

#define DES_BUF_WIDTH  512
#define DES_SCR_WIDTH  480
#define DES_SCR_HEIGHT 272

static unsigned int __attribute__((aligned(16))) g_cmd_list[262144];
static void *g_fb0 = NULL;
static void *g_fb1 = NULL;
static void *g_zbuf = NULL;

/* Fallback ground grid shown until a cooked DESM map is placed in assets/ */
static DesVertex __attribute__((aligned(16))) g_grid_verts[48];

static void build_reference_grid(void) {
    int idx = 0;
    for (int i = -5; i <= 5; ++i) {
        float c = (float)i * 2.0f;
        uint32_t col = (i == 0) ? 0xFF7088A8u : 0xFF343C46u;
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col, c,     0.0f, -10.0f };
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col, c,     0.0f,  10.0f };
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col, -10.0f, 0.0f, c     };
        g_grid_verts[idx++] = (DesVertex){ 0.0f, 0.0f, col,  10.0f, 0.0f, c     };
    }
}

int des_engine_init(void) {
    build_reference_grid();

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

    sceGuFog(12.0f, 44.0f, 0xFF14181Eu);
    sceGuEnable(GU_FOG);

    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    return 0;
}

void des_engine_shutdown(void) {
    sceGuTerm();
}

void des_engine_step(DesPlayerState *st, float dt) {
    SceCtrlData pad;
    sceCtrlReadBufferPositive(&pad, 1);

    unsigned int btns = pad.Buttons;
    unsigned int pressed  = btns & ~st->prev_buttons;
    unsigned int released = ~btns & st->prev_buttons;
    st->prev_buttons = btns;

    /* D-Pad Left / Right turns camera yaw */
    if (btns & PSP_CTRL_LEFT)  st->cam_yaw += 2.1f * dt;
    if (btns & PSP_CTRL_RIGHT) st->cam_yaw -= 2.1f * dt;

    /* Circle: tap release = dodge roll, hold >= 12 frames = sprint */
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
    sceGuClearColor(0xFF14181Eu);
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
    sceGuDrawArray(GU_LINES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 44, 0, g_grid_verts);

    /* Player marker box colored by active state (idle / roll / item / attack) */
    uint32_t body_col = 0xFFC8C2B8u;
    if (st->roll_frames > 0)        body_col = 0xFF55CCFFu;
    else if (st->attack_frames > 0) body_col = 0xFF4455EEu;
    else if (st->item_frames > 0)   body_col = 0xFF55DD66u;

    DesVertex marker[6] = {
        { 0.0f, 0.0f, body_col, -0.25f, 0.0f,  0.0f },
        { 0.0f, 0.0f, body_col,  0.25f, 0.0f,  0.0f },
        { 0.0f, 0.0f, body_col,  0.0f,  1.65f, 0.0f },
        { 0.0f, 0.0f, 0xFFE0B040u, 0.0f, 0.9f, 0.0f },
        { 0.0f, 0.0f, 0xFFE0B040u, 0.0f, 0.9f, 0.65f },
        { 0.0f, 0.0f, 0xFFE0B040u, 0.0f, 1.1f, 0.25f },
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
