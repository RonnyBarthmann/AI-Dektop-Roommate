/* figure_priv.h - internals shared between figure.c, figphys.c and figdraw.c */
#ifndef FIGURE_PRIV_H
#define FIGURE_PRIV_H

#include "figure.h"

/* body proportions in "units" (1 unit = figure.scale pixels). The figure is ~170 units tall. */
#define U_TORSO   52.0f
#define U_NECK     8.0f
#define U_HEAD_R  27.0f
#define U_SH_W    13.0f
#define U_HIP_W    8.0f
#define U_UARM    34.0f
#define U_FARM    32.0f
#define U_THIGH   46.0f
#define U_SHIN    44.0f
#define U_FOOT    17.0f

vec2 fig_rotv(vec2 v, float r);
void fig_update_skeleton(figure *f, float dt);
void fig_update_physics(figure *f, float dt);

#endif
