/*
  vec.h — tiny 3-vector helpers (part of Flight Club for Playdate)

  This code is covered by the GNU General Public License v2.
  Port of framework3d/Tools3d.java, Copyright 2001-2003 Dan Burton.
*/
#ifndef FC_VEC_H
#define FC_VEC_H

#include <math.h>

typedef struct { float x, y, z; } vec3;

static inline vec3 v3(float x, float y, float z) { vec3 r = { x, y, z }; return r; }
static inline vec3 v3add(vec3 a, vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline vec3 v3sub(vec3 a, vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline vec3 v3scale(vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v3dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline vec3 v3cross(vec3 a, vec3 b) {
	return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v3len(vec3 a) { return sqrtf(v3dot(a, a)); }
static inline vec3 v3unit(vec3 a) {
	float l = v3len(a);
	return l > 0 ? v3scale(a, 1.0f / l) : a;
}
static inline vec3 v3lerp(vec3 a, vec3 b, float t) {
	return v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

#endif
