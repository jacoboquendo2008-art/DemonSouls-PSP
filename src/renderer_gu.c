#include "engine_types.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

#define FB_STRIDE 512
#define VIEW_W    480
#define VIEW_H    272

typedef struct {
    uint32_t col;
    float x, y, z;
} LineVert;

static unsigned int __attribute__((aligned(16))) g_list[262144];
static LineVert __attribute__((aligned(16))) g_floor[52];
static LineVert __attribute__((aligned(16))) g_bones[256];

int renderer_init(void) {
    int k = 0;
    for (int i = -6; i cam_pitch) * a->cam_dist;
    float vert  = sinf(a->cam_pitch) * a->cam_dist + 0.9f;
    ScePspFVector3 eye    = { a->pos.x - sinf(a->cam_yaw) * horiz, a->pos.y + vert, a->pos.z - cosf(a->cam_yaw) * horiz };
    ScePspFVector3 target = { a->pos.x, a->pos.y + 0.95f, a->pos.z };
    ScePspFVector3 up     = { 0.0f, 1.0f, 0.0f };

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumLookAt(&eye, &target, &up);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 52, 0, g_floor);

    uint32_t bone_col = 0xFFD8D0C4u;
    if (a->state == STATE_ROLL)        bone_col = 0xFF66D8FFu;
    else if (a->state == STATE_ATTACK) bone_col = 0xFF4466FFu;
    else if (a->state == STATE_ITEM)   bone_col = 0xFF55E077u;

    int lverts = 0;
    for (uint32_t i = 0; i < rig->bone_count && lverts + 2 <= 256; ++i) {
        int16_t p = rig->parents[i];
        if (p < 0 || (uint32_t)p >= rig->bone_count) continue;
        const float *pm = rig->world_mats[p].m;
        const float *cm = rig->world_mats[i].m;
        g_bones[lverts++] = (LineVert){ bone_col, pm[12], pm[13], pm[14] };
        g_bones[lverts++] = (LineVert){ bone_col, cm[12], cm[13], cm[14] };
    }

    ScePspFVector3 origin = { a->pos.x, a->pos.y, a->pos.z };
    sceGumTranslate(&origin);
    sceGumRotateY(a->yaw);
    if (lverts > 0) {
        sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, lverts, 0, g_bones);
    }

    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

void renderer_shutdown(void) {
    sceGuTerm();
}