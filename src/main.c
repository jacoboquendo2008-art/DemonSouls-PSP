#include "engine_types.h"
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspaudio.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
static volatile int g_bgm_playing = 0;

static int on_exit_cb(int a1, int a2, void *c) {
    (void)a1; (void)a2; (void)c;
    g_active = 0;
    g_bgm_playing = 0;
    return 0;
}

static int cb_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int id = sceKernelCreateCallback("despspport_exit", on_exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

static int bgm_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    FILE *fp = fopen("assets/menu_bgm.pcm", "rb");
    if (!fp) return 0;
    const int samples = 1024;
    const size_t chunk_bytes = (size_t)samples * 4u;
    int16_t *buf = (int16_t *)memalign(64, chunk_bytes);
    int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, samples, PSP_AUDIO_FORMAT_STEREO);
    if (buf && ch >= 0) {
        while (g_bgm_playing && g_active) {
            size_t got = fread(buf, 1, chunk_bytes, fp);
            if (got < chunk_bytes) {
                memset(((uint8_t *)buf) + got, 0, chunk_bytes - got);
                fseek(fp, 0, SEEK_SET);
            }
            sceAudioOutputBlocking(ch, PSP_AUDIO_VOLUME_MAX, buf);
        }
    }
    if (ch >= 0) sceAudioChRelease(ch);
    free(buf);
    fclose(fp);
    return 0;
}

static uint8_t *load_rgba_512(const char *path) {
    const size_t bytes = 512u * 512u * 4u;
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    uint8_t *buf = (uint8_t *)memalign(16, bytes);
    if (!buf || fread(buf, 1, bytes, fp) != bytes) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    return buf;
}

static void gu_setup_2d(void *fb0, void *fb1, void *zb) {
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

static void draw_screen_512(const void *tex, uint32_t col) {
    g_quad[0] = (TitleVert){ 0.0f,   0.0f,   col, 0.0f,   0.0f,   0.0f };
    g_quad[1] = (TitleVert){ 480.0f, 272.0f, col, 480.0f, 272.0f, 0.0f };
    sceKernelDcacheWritebackAll();
    sceGuStart(GU_DIRECT, g_title_list);
    sceGuClearColor(0xFF000000u);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    if (tex) {
        sceGuTexImage(0, 512, 512, 512, tex);
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
    }
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

static void draw_solid_rect(float x, float y, float w, float h, uint32_t col) {
    g_quad[0] = (TitleVert){ 0.0f, 0.0f, col, x,     y,     0.0f };
    g_quad[1] = (TitleVert){ 0.0f, 0.0f, col, x + w, y + h, 0.0f };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
    sceGuEnable(GU_TEXTURE_2D);
}

static int run_char_creation(SceCtrlData *pad, uint32_t *prev) {
    uint8_t *base = load_rgba_512("assets/edit_app_base.rgba");
    int vals[7] = { 72, 52, 8, 92, 78, 56, 50 };
    int sel = 1; /* Start on Pigment row */
    float head_yaw = 0.0f;
    int confirmed = 0;

    while (g_active) {
        sceCtrlReadBufferPositive(pad, 1);
        uint32_t pressed = pad->Buttons & ~(*prev);
        *prev = pad->Buttons;

        if (pressed & PSP_CTRL_UP)   sel = (sel + 6) % 7;
        if (pressed & PSP_CTRL_DOWN) sel = (sel + 1) % 7;
        if ((pad->Buttons & PSP_CTRL_LEFT) && vals[sel] > 0)    vals[sel] -= 1;
        if ((pad->Buttons & PSP_CTRL_RIGHT) && vals[sel] < 100) vals[sel] += 1;
        if (pressed & PSP_CTRL_CIRCLE) { confirmed = 0; break; }
        if (pressed & PSP_CTRL_START)  { confirmed = 1; break; }

        float ax = ((float)pad->Lx - 128.0f) / 128.0f;
        if (ax > 0.2f || ax < -0.2f) head_yaw += ax * 0.05f;

        g_quad[0] = (TitleVert){ 0.0f,   0.0f,   0xFFFFFFFFu, 0.0f,   0.0f,   0.0f };
        g_quad[1] = (TitleVert){ 480.0f, 272.0f, 0xFFFFFFFFu, 480.0f, 272.0f, 0.0f };
        sceKernelDcacheWritebackAll();

        sceGuStart(GU_DIRECT, g_title_list);
        sceGuClearColor(0xFF0E0A0Au);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        if (base) {
            sceGuTexImage(0, 512, 512, 512, base);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, g_quad);
        }

        /* Crimson active-row highlight */
        float ry = 60.0f + (float)sel * 26.0f;
        draw_solid_rect(90.0f, ry, 106.0f, 16.0f, 0xA83214E6u);

        /* 7 live slider tick markers */
        for (int i = 0; i != 7; ++i) {
            float sy = 60.0f + (float)i * 26.0f + 1.0f;
            float sx = 204.0f + ((float)vals[i] / 100.0f) * 118.0f;
            draw_solid_rect(sx, sy, 4.0f, 9.0f, (i == sel) ? 0xFF70D8FFu : 0xFFC8B48Cu);
        }

        /* Live skin-tinted preview block inside right viewport (rotates X with analog stick) */
        uint32_t r = (uint32_t)(115 + vals[1] + (vals[4] - 50) / 2);
        uint32_t g = (uint32_t)(95 + vals[1] - (vals[6] - 50) / 3);
        uint32_t b = (uint32_t)(72 + (vals[2] - 50) / 2 + vals[1] / 2);
        if (r > 255u) r = 255u;
        if (g > 255u) g = 255u;
        if (b > 255u) b = 255u;
        uint32_t skin_col = 0xFF000000u | (b << 16) | (g << 8) | r;
        float cx = 399.0f + (head_yaw * 6.0f);
        if (cx < 375.0f) cx = 375.0f;
        if (cx > 423.0f) cx = 423.0f;
        draw_solid_rect(cx - 28.0f, 68.0f, 56.0f, 52.0f, 0xFF1E1A98u); /* hair */
        draw_solid_rect(cx - 20.0f, 84.0f, 40.0f, 50.0f, skin_col);    /* face */
        draw_solid_rect(cx - 32.0f, 140.0f, 64.0f, 58.0f, skin_col);   /* shoulders */

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    free(base);
    return confirmed;
}
static void play_boot_and_title(void) {
    void *fb0 = guGetStaticVramBuffer(512, 272, GU_PSM_8888);
    void *fb1 = guGetStaticVramBuffer(512, 272, GU_PSM_8888);
    void *zb  = guGetStaticVramBuffer(512, 272, GU_PSM_4444);
    gu_setup_2d(fb0, fb1, zb);

    SceCtrlData pad;
    sceCtrlReadBufferPositive(&pad, 1);
    uint32_t prev = pad.Buttons;

    const char *splashes[3] = {
        "assets/splash_0.rgba",
        "assets/splash_1.rgba",
        "assets/splash_2.rgba"
    };
    for (int s = 0; s != 3; ++s) {
        if (!g_active) break;
        uint8_t *sbuf = load_rgba_512(splashes[s]);
        if (!sbuf) continue;
        for (int t = 0; t != 120; ++t) {
            if (!g_active) break;
            sceCtrlReadBufferPositive(&pad, 1);
            uint32_t pressed = pad.Buttons & ~prev;
            prev = pad.Buttons;
            if (pressed & (PSP_CTRL_START | PSP_CTRL_CROSS)) break;
            uint32_t alpha = 255u;
            if (t < 20) alpha = (uint32_t)(t * 255 / 20);
            else if (t >= 100) alpha = (uint32_t)((119 - t) * 255 / 20);
            draw_screen_512(sbuf, (alpha << 24) | 0x00FFFFFFu);
        }
        free(sbuf);
    }

    g_bgm_playing = 1;
    int ath = sceKernelCreateThread("des_bgm", bgm_thread, 0x12, 0x4000, 0, 0);
    if (ath >= 0) sceKernelStartThread(ath, 0, 0);

    uint8_t *tex_press = load_rgba_512("assets/title_press.rgba");
    uint8_t *tex_new   = load_rgba_512("assets/title_new.rgba");
    uint8_t *tex_load  = load_rgba_512("assets/title_load.rgba");

    int menu_open = 0;
    int cursor = 0; /* 0 = NEW GAME, 1 = LOAD GAME */
    while (g_active) {
        sceCtrlReadBufferPositive(&pad, 1);
        uint32_t pressed = pad.Buttons & ~prev;
        prev = pad.Buttons;

        if (!menu_open) {
            if (pressed & (PSP_CTRL_START | PSP_CTRL_CROSS)) {
                menu_open = 1;
                cursor = 0;
            }
            draw_screen_512(tex_press, 0xFFFFFFFFu);
        } else {
            if (pressed & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
                cursor = cursor ? 0 : 1;
            }
            if (pressed & PSP_CTRL_CIRCLE) {
                menu_open = 0;
            } else if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
                if (cursor == 0) {
                    if (run_char_creation(&pad, &prev)) break;
                } else {
                    break;
                }
            }
            draw_screen_512(cursor ? tex_load : tex_new, 0xFFFFFFFFu);
        }
    }

    g_bgm_playing = 0;
    if (ath >= 0) sceKernelWaitThreadEnd(ath, NULL);
    free(tex_press);
    free(tex_new);
    free(tex_load);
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