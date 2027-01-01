#pragma once
#include <stdint.h>

typedef struct {
    float x, y, z;
} Vec3;

typedef struct {
    float x, y, z, w;
} Quat;

typedef struct {
    float m[16];
} Mat4;

typedef enum {
    STATE_IDLE = 0,
    STATE_MOVE,
    STATE_SPRINT,
    STATE_ROLL,
    STATE_ITEM,
    STATE_ATTACK
} ActorState;

typedef struct {
    Vec3 pos;
    Vec3 vel;
    float yaw;
    float cam_yaw;
    float cam_pitch;
    float cam_dist;
    ActorState state;
    float state_time;
    uint32_t circle_hold_ticks;
    uint32_t prev_buttons;
} Actor;

typedef struct {
    uint32_t bone_count;
    uint32_t frame_count;
    int16_t *parents;
    float *samples; /* frame_count * bone_count * 7: tx, ty, tz, qx, qy, qz, qw */
    Mat4 *world_mats;
    float playback_frame;
} AnimRig;

int  rig_init_default(AnimRig *rig);
int  rig_load_des_anim(AnimRig *rig, const char *path, uint32_t bone_count);
void rig_evaluate(AnimRig *rig, float dt, ActorState state);
void rig_free(AnimRig *rig);

void world_reset_actor(Actor *a);
void world_tick(Actor *a, float dt, uint32_t buttons, uint8_t lx, uint8_t ly);

int  renderer_init(void);
void renderer_draw_frame(const Actor *a, const AnimRig *rig);
void renderer_shutdown(void);
