#pragma once
#include <stdint.h>

#define DESM_MAGIC 0x4D534544u /* "DESM" */
#define DESC_MAGIC 0x43534544u /* "DESC" */
#define DESA_MAGIC 0x41534544u /* "DESA" */

typedef struct __attribute__((packed)) {
    float u;
    float v;
    uint32_t color;
    float x;
    float y;
    float z;
} DesVertex;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t version;
    uint32_t vertex_count;
    uint32_t tex_size;
} DesMeshHeader;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t version;
    uint32_t clip_count;
    uint32_t frame_count;
    uint32_t vertex_count;
} DesAnimHeader;

typedef struct {
    float x;
    float y;
    float z;
    float facing_yaw;
    float cam_yaw;
    float cam_dist;
    float cam_height;
    uint32_t circle_hold;
    int roll_frames;
    int item_frames;
    int attack_frames;
    uint32_t prev_buttons;
} DesPlayerState;

int des_engine_init(void);
void des_engine_shutdown(void);
void des_engine_step(DesPlayerState *st, float dt);
void des_engine_render(const DesPlayerState *st);
