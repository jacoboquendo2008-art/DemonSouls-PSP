#include "engine_types.h"
#include <pspctrl.h>
#include <math.h>

void world_reset_actor(Actor *a) {
    a->pos = (Vec3){ 0.0f, 0.0f, 0.0f };
    a->vel = (Vec3){ 0.0f, 0.0f, 0.0f };
    a->yaw = 0.0f;
    a->cam_yaw = 0.0f;
    a->cam_pitch = 0.28f;
    a->cam_dist = 4.4f;
    a->state = STATE_IDLE;
    a->state_time = 0.0f;
    a->circle_hold_ticks = 0u;
    a->prev_buttons = 0u;
}

void world_tick(Actor *a, float dt, uint32_t buttons, uint8_t lx, uint8_t ly) {
    uint32_t pressed  = buttons & ~a->prev_buttons;
    uint32_t released = ~buttons & a->prev_buttons;
    a->prev_buttons = buttons;

    if (buttons & PSP_CTRL_LEFT)  a->cam_yaw += 2.2f * dt;
    if (buttons & PSP_CTRL_RIGHT) a->cam_yaw -= 2.2f * dt;
    if (buttons & PSP_CTRL_UP)    a->cam_pitch += 1.1f * dt;
    if (buttons & PSP_CTRL_DOWN)  a->cam_pitch -= 1.1f * dt;
    if (a->cam_pitch < 0.08f) a->cam_pitch = 0.08f;
    if (a->cam_pitch > 0.95f) a->cam_pitch = 0.95f;

    if (buttons & PSP_CTRL_CIRCLE) {
        a->circle_hold_ticks++;
    } else {
        if ((released & PSP_CTRL_CIRCLE) && a->circle_hold_ticks > 0u && a->circle_hold_ticks < 12u) {
            if (a->state != STATE_ROLL) {
                a->state = STATE_ROLL;
                a->state_time = 0.42f;
            }
        }
        a->circle_hold_ticks = 0u;
    }

    if ((pressed & PSP_CTRL_SQUARE) && a->state != STATE_ROLL) {
        a->state = STATE_ITEM;
        a->state_time = 0.65f;
    }
    if ((pressed & PSP_CTRL_RTRIGGER) && a->state != STATE_ROLL) {
        a->state = STATE_ATTACK;
        a->state_time = 0.48f;
    }

    if (a->state == STATE_ROLL || a->state == STATE_ITEM || a->state == STATE_ATTACK) {
        a->state_time -= dt;
        if (a->state == STATE_ROLL) {
            a->vel.x = sinf(a->yaw) * 6.4f;
            a->vel.z = cosf(a->yaw) * 6.4f;
        } else {
            a->vel.x *= 0.85f;
            a->vel.z *= 0.85f;
        }
        if (a->state_time <= 0.0f) {
            a->state = STATE_IDLE;
            a->state_time = 0.0f;
        }
    } else {
        float sx = ((float)lx - 128.0f) / 128.0f;
        float sy = ((float)ly - 128.0f) / 128.0f;
        if (fabsf(sx) < 0.16f) sx = 0.0f;
        if (fabsf(sy) < 0.16f) sy = 0.0f;

        float fx = sinf(a->cam_yaw), fz = cosf(a->cam_yaw);
        float rx = cosf(a->cam_yaw), rz = -sinf(a->cam_yaw);
        float mx = fx * (-sy) + rx * sx;
        float mz = fz * (-sy) + rz * sx;
        float len = sqrtf(mx * mx + mz * mz);

        if (len > 0.01f) {
            mx /= len;
            mz /= len;
            int sprinting = (a->circle_hold_ticks >= 12u);
            float spd = sprinting ? 5.8f : 3.3f;
            a->vel.x = mx * spd;
            a->vel.z = mz * spd;
            a->yaw = atan2f(mx, mz);
            a->state = sprinting ? STATE_SPRINT : STATE_MOVE;
        } else {
            a->vel.x = 0.0f;
            a->vel.z = 0.0f;
            a->state = STATE_IDLE;
        }
    }

    a->pos.x += a->vel.x * dt;
    a->pos.z += a->vel.z * dt;
    a->pos.y = 0.0f;
}