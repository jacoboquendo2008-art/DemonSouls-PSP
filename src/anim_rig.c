#include "engine_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void mat4_identity(Mat4 *out) {
    memset(out->m, 0, sizeof(out->m));
    out->m[0] = out->m[5] = out->m[10] = out->m[15] = 1.0f;
}

static void mat4_from_tq(Mat4 *out, Vec3 t, Quat q) {
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

    out->m[0]  = 1.0f - 2.0f * (yy + zz);
    out->m[1]  = 2.0f * (xy + wz);
    out->m[2]  = 2.0f * (xz - wy);
    out->m[3]  = 0.0f;

    out->m[4]  = 2.0f * (xy - wz);
    out->m[5]  = 1.0f - 2.0f * (xx + zz);
    out->m[6]  = 2.0f * (yz + wx);
    out->m[7]  = 0.0f;

    out->m[8]  = 2.0f * (xz + wy);
    out->m[9]  = 2.0f * (yz - wx);
    out->m[10] = 1.0f - 2.0f * (xx + yy);
    out->m[11] = 0.0f;

    out->m[12] = t.x;
    out->m[13] = t.y;
    out->m[14] = t.z;
    out->m[15] = 1.0f;
}

static void mat4_mul(Mat4 *out, const Mat4 *a, const Mat4 *b) {
    Mat4 r;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r.m[col * 4 + row] =
                a->m[0 * 4 + row] * b->m[col * 4 + 0] +
                a->m[1 * 4 + row] * b->m[col * 4 + 1] +
                a->m[2 * 4 + row] * b->m[col * 4 + 2] +
                a->m[3 * 4 + row] * b->m[col * 4 + 3];
        }
    }
    *out = r;
}

static Quat quat_nlerp(Quat a, Quat b, float t) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f) {
        b.x = -b.x; b.y = -b.y; b.z = -b.z; b.w = -b.w;
    }
    Quat q = {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        a.w + (b.w - a.w) * t
    };
    float len = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len > 1e-6f) {
        float inv = 1.0f / len;
        q.x *= inv; q.y *= inv; q.z *= inv; q.w *= inv;
    } else {
        q = (Quat){ 0.0f, 0.0f, 0.0f, 1.0f };
    }
    return q;
}

int rig_init_default(AnimRig *rig) {
    memset(rig, 0, sizeof(*rig));
    /* Built-in 12-bone humanoid hierarchy used until assets/anim.bin is loaded */
    static const int16_t kParents[12] = { -1, 0, 1, 2, 2, 4, 5, 2, 7, 0, 9, 0 };
    static const float kOffsets[12][3] = {
        {  0.00f, 0.92f, 0.00f }, /* 0 Pelvis */
        {  0.00f, 0.28f, 0.00f }, /* 1 Spine */
        {  0.00f, 0.26f, 0.00f }, /* 2 Chest */
        {  0.00f, 0.22f, 0.00f }, /* 3 Head */
        { -0.20f, 0.00f, 0.00f }, /* 4 L_Shoulder */
        { -0.26f, -0.18f, 0.00f },/* 5 L_Elbow */
        { -0.06f, -0.26f, 0.08f },/* 6 L_Hand */
        {  0.20f, 0.00f, 0.00f }, /* 7 R_Shoulder */
        {  0.26f, -0.18f, 0.00f },/* 8 R_Elbow */
        { -0.11f, -0.45f, 0.00f },/* 9 L_Knee */
        {  0.00f, -0.46f, 0.00f },/* 10 L_Foot */
        {  0.11f, -0.45f, 0.00f } /* 11 R_Knee */
    };

    rig->bone_count = 12u;
    rig->frame_count = 1u;
    rig->parents = (int16_t *)malloc(12u * sizeof(int16_t));
    rig->samples = (float *)malloc(12u * 7u * sizeof(float));
    rig->world_mats = (Mat4 *)malloc(12u * sizeof(Mat4));
    if (!rig->parents || !rig->samples || !rig->world_mats) return -1;

    memcpy(rig->parents, kParents, sizeof(kParents));
    for (uint32_t i = 0; i < 12u; ++i) {
        float *s = &rig->samples[i * 7u];
        s[0] = kOffsets[i][0];
        s[1] = kOffsets[i][1];
        s[2] = kOffsets[i][2];
        s[3] = 0.0f; s[4] = 0.0f; s[5] = 0.0f; s[6] = 1.0f;
        mat4_identity(&rig->world_mats[i]);
    }
    return 0;
}

int rig_load_des_anim(AnimRig *rig, const char *path, uint32_t bone_count) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint32_t hdr[5];
    if (fread(hdr, sizeof(uint32_t), 5, fp) != 5 || hdr[0] != 0x41534544u) {
        fclose(fp);
        return -1;
    }
    uint32_t frames = hdr[3];
    uint32_t tracks = (bone_count > 0u) ? bone_count : hdr[4];
    if (frames == 0u || tracks == 0u) {
        fclose(fp);
        return -1;
    }
    size_t nfloats = (size_t)frames * (size_t)tracks * 7u;
    float *buf = (float *)malloc(nfloats * sizeof(float));
    int16_t *par = (int16_t *)malloc((size_t)tracks * sizeof(int16_t));
    Mat4 *wm = (Mat4 *)malloc((size_t)tracks * sizeof(Mat4));
    if (!buf || !par || !wm || fread(buf, sizeof(float), nfloats, fp) != nfloats) {
        free(buf); free(par); free(wm);
        fclose(fp);
        return -1;
    }
    fclose(fp);

    rig_free(rig);
    rig->bone_count = tracks;
    rig->frame_count = frames;
    rig->samples = buf;
    rig->parents = par;
    rig->world_mats = wm;
    for (uint32_t i = 0; i < tracks; ++i) {
        rig->parents[i] = (i == 0u) ? -1 : (int16_t)(i - 1u);
        mat4_identity(&rig->world_mats[i]);
    }
    return 0;
}

void rig_evaluate(AnimRig *rig, float dt, ActorState state) {
    if (!rig || rig->bone_count == 0u || rig->frame_count == 0u) return;

    float fps = 24.0f;
    if (state == STATE_SPRINT) fps = 38.0f;
    else if (state == STATE_ROLL) fps = 44.0f;
    else if (state == STATE_ATTACK) fps = 34.0f;

    rig->playback_frame += fps * dt;
    while (rig->playback_frame >= (float)rig->frame_count) {
        rig->playback_frame -= (float)rig->frame_count;
    }

    uint32_t f0 = (uint32_t)rig->playback_frame;
    uint32_t f1 = (f0 + 1u) % rig->frame_count;
    float alpha = rig->playback_frame - (float)f0;

    for (uint32_t b = 0; b < rig->bone_count; ++b) {
        const float *s0 = &rig->samples[((size_t)f0 * rig->bone_count + b) * 7u];
        const float *s1 = &rig->samples[((size_t)f1 * rig->bone_count + b) * 7u];
        Vec3 t = {
            s0[0] + (s1[0] - s0[0]) * alpha,
            s0[1] + (s1[1] - s0[1]) * alpha,
            s0[2] + (s1[2] - s0[2]) * alpha
        };
        Quat q = quat_nlerp(
            (Quat){ s0[3], s0[4], s0[5], s0[6] },
            (Quat){ s1[3], s1[4], s1[5], s1[6] },
            alpha
        );
        Mat4 local;
        mat4_from_tq(&local, t, q);
        int16_t p = rig->parents[b];
        if (p >= 0 && (uint32_t)p < rig->bone_count) {
            mat4_mul(&rig->world_mats[b], &rig->world_mats[p], &local);
        } else {
            rig->world_mats[b] = local;
        }
    }
}

void rig_free(AnimRig *rig) {
    free(rig->parents);
    free(rig->samples);
    free(rig->world_mats);
    memset(rig, 0, sizeof(*rig));
}
