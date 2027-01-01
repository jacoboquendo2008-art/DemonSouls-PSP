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
static TitleVert __attribute__((aligned(16))) g_quad[2];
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

static void gu_setup_2d(void) {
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
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

static void draw_tex_quad(const void *tex, int tw, int th, float u1, float v1, uint32_t col) {
    g_quad[0] = (TitleVert){ 0.0f, 0.0f, col, 0.0f,   0.0f,   0.0f };
    g_quad[1] = (TitleVert){ u1,   v1,   col, 480.0f, 272.0f, 0.0f };
    sceKernelDcacheWritebackAll();
    sceGuStart(GU_DIRECT, g_title_list);
    sceGuClearColor(0xFF000000u);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuTexImage(0, tw, th, tw, tex);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

static void play_boot_and_title(void) {
    gu_setup_2d();
    SceCtrlData pad;
    uint32_t prev = 0u;

    /* 1. Sequential PS3 boot logos with fade-in, hold, and fade-out (skippable) */
    const char *splashes[3] = { "assets/splash_0.rgba", "assets/splash_1.rgba", "assets/splash_2.rgba" };
    const size_t sbytes = 512u * 512u * 4u;
    uint8_t *sbuf = (uint8_t *)memalign(16, sbytes);
    if (sbuf) {
        int s = 0;
        while (s != 3) {
            if (!g_active) break;
            FILE *fp = fopen(splashes[s], "rb");
            if (fp && fread(sbuf, 1, sbytes, fp) == sbytes) {
                fclose(fp);
                int t = 0;
                while (t != 120) {
                    if (!g_active) break;
                    sceCtrlReadBufferPositive(&pad, 1);
                    uint32_t pressed = pad.Buttons & ~prev;
                    prev = pad.Buttons;
                    if (pressed & (PSP_CTRL_START | PSP_CTRL_CROSS)) break;
                    uint32_t alpha = 255u;
                    if (t < 20) alpha = (uint32_t)(t * 255 / 20);
                    else if (t >= 100) alpha = (uint32_t)((119 - t) * 255 / 20);
                    uint32_t col = (alpha << 24) | 0x00FFFFFFu;
                    draw_tex_quad(sbuf, 512, 512, 480.0f, 272.0f, col);
                    ++t;
                }
            } else if (fp) {
                fclose(fp);
            }
            ++s;
        }
        free(sbuf);
    }

    /* 2. Looping ds_title.pam video until Start or Cross */
    FILE *lf = fopen("assets/title_loop.bin", "rb");
    uint32_t hdr[4] = { 0u, 0u, 0u, 0u };
    uint8_t *loop_buf = NULL;
    const size_t fbytes = 256u * 256u * 4u;
    if (lf && fread(hdr, 4, 4, lf) == 4 && hdr[0] == 0x4C545344u && hdr[1] > 0u) {
        loop_buf = (uint8_t *)memalign(16, (size_t)hdr[1] * fbytes);
        if (loop_buf && fread(loop_buf, fbytes, hdr[1], lf) != hdr[1]) {
            free(loop_buf);
            loop_buf = NULL;
        }
    }
    if (lf) fclose(lf);

    uint32_t tick = 0u;
    while (g_active) {
        sceCtrlReadBufferPositive(&pad, 1);
        uint32_t pressed = pad.Buttons & ~prev;
        prev = pad.Buttons;
        if (pressed & (PSP_CTRL_START | PSP_CTRL_CROSS)) break;
        if (loop_buf) {
            uint32_t fi = (tick / 4u) % hdr[1];
            draw_tex_quad(loop_buf + (size_t)fi * fbytes, 256, 256, 256.0f, 144.0f, 0xFFFFFFFFu);
        }
        ++tick;
    }

    free(loop_buf);
    sceGuTerm();
}

int main(void) {
    int th = sceKernelCreateThread("despspport_sys", cb_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    play_boot_and_title();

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
