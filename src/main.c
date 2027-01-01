#include "des_engine.h"
#include <pspkernel.h>
#include <pspctrl.h>

PSP_MODULE_INFO("despspport", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static volatile int g_running = 1;

static int on_exit(int arg1, int arg2, void *common) {
    (void)arg1; (void)arg2; (void)common;
    g_running = 0;
    return 0;
}

static int exit_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int cb = sceKernelCreateCallback("despspport_exit", on_exit, NULL);
    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}

int main(void) {
    int th = sceKernelCreateThread("despspport_cb", exit_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    des_engine_init();

    DesPlayerState player = {
        .x = 0.0f, .y = 0.0f, .z = 0.0f,
        .facing_yaw = 0.0f,
        .cam_yaw = 0.0f,
        .cam_dist = 4.6f,
        .cam_height = 2.1f,
    };

    while (g_running) {
        des_engine_step(&player, 1.0f / 60.0f);
        des_engine_render(&player);
    }

    des_engine_shutdown();
    sceKernelExitGame();
    return 0;
}
