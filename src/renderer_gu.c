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
    for (int i = -6; i != 7; ++i) {
        float p = (float)i * 1.5f;
        uint32_t c = (i == 0) ? 0xFFE0B860u : 0xFF55667Au;
        g_floor[k++] = (LineVert){ c,  p,    0.0f, -9.0f };
        g_floor[k++] = (LineVert){ c,  p,    0.0f,  9.0f };
        g_floor[k++] = (LineVert){ c, -9.0f, 0.0f,  p    };
        g_floor[k++] = (LineVert){ c,  9.0f, 0.0f,  p    };
    }

    void *fb0 = guGetStaticVramBuffer(FB_STRIDE, VIEW_H, GU_PSM_8888);
    void *fb1 = guGetStaticVramBuffer(FB_STRIDE, VIEW_H, GU_PSM_8888);
    void *zb  = guGetStaticVramBuffer(FB_STRIDE, VIEW_H, GU_PSM_4444);

    sceGuInit();
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, fb0, FB_STRIDE);
    sceGuDispBuffer(VIEW_W, VIEW_H, fb1, FB_STRIDE);
    sceGuDepthBuffer(zb, FB_STRIDE);
    sceGuOffset(2048 - (VIEW_W / 2), 2048 - (VIEW_H / 2));
    sceGuViewport(2048, 2048, VIEW_W, VIEW_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, VIEW_W, VIEW_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    return 0;
}

void renderer_draw_frame(const Actor *a, const AnimRig *rig) {
    sceGuStart(GU_DIRECT, g_list);
    sceGuClearColor(0xFF1E2633u);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(54.0f, (float)VIEW_W / (float)VIEW_H, 0.2f, 100.0f);

    float horiz = cosf(a->cam_pitch) * a->cam_dist;
    float vert  = sinf(a->cam_pitch) * a->cam_dist + 0.9f;
    ScePspFVector3 eye    = { a->pos.x - sinf(a->cam_yaw) * horiz, a->pos.y + vert, a->pos.z - cosf(a->cam_yaw) * horiz };
    ScePspFVector3 target = { a->pos.x, a->pos.y + 0.95f, a->pos.z };
    ScePspFVector3 up     = { 0.0f, 1.0f, 0.0f };

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumLookAt(&eye, &target, &up);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();
    sceKernelDcacheWritebackAll();
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 52, 0, g_floor);

    uint32_t bone_col = 0xFFD8D0C4u;
    if (a->state == STATE_ROLL)        bone_col = 0xFF66D8FFu;
    else if (a->state == STATE_ATTACK) bone_col = 0xFF4466FFu;
    else if (a->state == STATE_ITEM)   bone_col = 0xFF55E077u;

    int lverts = 0;
    uint32_t i = 0;
    while (i != rig->bone_count) {
        if (lverts == 256) break;
        int16_t p = rig->parents[i];
        if (p >= 0) {
            if ((uint32_t)p != rig->bone_count) {
                const float *pm = rig->world_mats[p].m;
                const float *cm = rig->world_mats[i].m;
                g_bones[lverts++] = (LineVert){ bone_col, pm[12], pm[13], pm[14] };
                g_bones[lverts++] = (LineVert){ bone_col, cm[12], cm[13], cm[14] };
            }
        }
        ++i;
    }

    ScePspFVector3 origin = { a->pos.x, a->pos.y, a->pos.z };
    sceGumTranslate(&origin);
    sceGumRotateY(a->yaw);
    sceGumUpdateMatrix();
    sceKernelDcacheWritebackAll();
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
