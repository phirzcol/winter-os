#ifndef CINDERHORN_RPG_H
#define CINDERHORN_RPG_H

#include <stdint.h>
#include <stdbool.h>

void rpg_on_start(void);
void rpg_on_switch_party(float *px, float *py, float *pz, int *hp);
void rpg_on_kill(int enemy_type);
void rpg_on_step(float dt, int gems, int beacons_lit, float *px, float *py, float *pz, int *hp);
void rpg_draw_hud(uint16_t *px, int w, int h, int ts);
float rpg_speed_mult(void);
float rpg_flame_reach(void);
float rpg_magnet_dist(void);

#endif
