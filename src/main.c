#include "engine_types.h"
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>

PSP_MODULE_INFO("despspport", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

typedef struct {
    float u, v;
    uint32_t col;
    float x, y, z;
} TitleVert;

static unsigned int __attribute__((aligned(16))) g_title_list[65536];
static TitleVert __attribute__((aligned(16))) g_title_quad[2];
static volatile int g_active = 1;

static int on_exit_cb(int a1, int a2, void *c) {
    (void)a1; (void)a2; (void)c;
    g_active = 0;
    return 0;
}

static int cb_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int id = sceKernelCreateCallback("despspport_exit", on_exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

static void run_title_screen(void) {
    const size_t tex_bytes = 512u * 512u * 4u;
    uint8_t *tex = (uint8_t *)memalign(16, tex_bytes);
    if (!tex) return;

    FILE *fp = fopen("assets/title_bg.rgba", "rb");
    if (!fp || fread(tex, 1, tex_bytes, fp) != tex_bytes) {
        if (fp) fclose(fp);
        free(tex);
        return;
    }
    fclose(fp);
    sceKernelDcacheWritebackAll();

    void *fb0 = guGetStaticVramBuffer(512, 272, GU_PSM_8888);
    void *fb1 = guGetStaticVramBuffer(512, 272, GU_PSM_8888);
    void *zb  = guGetStaticVramBuffer(512, 272, GU_PSM_4444);

    sceGuInit();
    sceGuStart(GU_DIRECT, g_title_list);
    sceGuDrawBuffer(GU_PSM_8888, fb0, 512);
    sceGuDispBuffer(480, 272, fb1, 512);
    sceGuDepthBuffer(zb, 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    g_title_quad[0] = (TitleVert){ 0.0f,   0.0f,   0xFFFFFFFFu, 0.0f,   0.0f,   0.0f };
    g_title_quad[1] = (TitleVert){ 480.0f, 272.0f, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
    sceKernelDcacheWritebackAll();

    SceCtrlData pad;
    while (g_active) {
        sceCtrlReadBufferPositive(&pad, 1);
        if (pad.Buttons & (PSP_CTRL_START | PSP_CTRL_CROSS)) {
            break;
        }
        sceGuStart(GU_DIRECT, g_title_list);
        sceGuClearColor(0xFF000000u);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        sceGuTexImage(0, 512, 512, 512, tex);
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_title_quad);
        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    sceGuTerm();
    free(tex);
}

int main(void) {
    int th = sceKernelCreateThread("despspport_sys", cb_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    run_title_screen();

    if (g_active) {
        Actor player;
        world_reset_actor(&player);

        AnimRig rig;
        rig_init_default(&rig);
        rig_load_des_anim(&rig, "assets/anim.bin", 0u);

        renderer_init();
        const float fixed_dt = 1.0f / 60.0f;
        SceCtrlData pad;
        while (g_active) {
            sceCtrlReadBufferPositive(&pad, 1);
            world_tick(&player, fixed_dt, pad.Buttons, pad.Lx, pad.Ly);
            rig_evaluate(&rig, fixed_dt, player.state);
            renderer_draw_frame(&player, &rig);
        }
        renderer_shutdown();
        rig_free(&rig);
    }

    sceKernelExitGame();
    return 0;
}
