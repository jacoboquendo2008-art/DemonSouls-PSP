#ifndef PLAYER_PROFILE_H
#define PLAYER_PROFILE_H
#include <stdint.h>
typedef struct {
    char name[17];
    int gender;
    int cls_idx;
    int hair_idx;
    int tune[6];
    int morph_w[6];
    int stats[8];
    int soul_level;
    int max_hp, hp;
    int max_mp, mp;
    int max_st, st;
    int32_t wep_r, wep_l, armor_id[4];
} PlayerProfile;
extern PlayerProfile g_player;
#endif
