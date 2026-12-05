/*
  render.h — 1-bit flat-shaded 3D for Flight Club on Playdate

  This code is covered by the GNU General Public License v2.
  Port of framework3d (CameraMan, Obj3d) by Dan Burton.
*/
#ifndef FC_RENDER_H
#define FC_RENDER_H

#include "pd_api.h"
#include "sim.h"

typedef struct {
	vec3 eye, focus;
	vec3 r, u, f;      /* right, up, forward */
	float scale;       /* pixels per unit at distance 1 */
	float far;         /* depth of vision */
	int wireClouds;    /* plan view: clouds as outlines so the map shows */
} Camera;

void render_init(PlaydateAPI* pd);
void camera_look(Camera* c, vec3 eye, vec3 focus);
/* Draws the world. `highlight` is the glider to mark (or -1). */
void render_world(PlaydateAPI* pd, const Sim* s, const Camera* cam, int highlight);

/* 17 dither levels, 0 = black .. 16 = white */
LCDColor shade_color(float brightness);

#endif
