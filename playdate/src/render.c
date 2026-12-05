/*
  render.c — 1-bit flat-shaded 3D for Flight Club on Playdate

  This code is covered by the GNU General Public License v2.
  Port of framework3d (CameraMan, Obj3d, Tail) by Dan Burton.

  Painter's algorithm like the original: everything on the ground is
  drawn first (nothing is below ground), then clouds, gliders and tails
  are depth-sorted and drawn far to near. Brightness maps to one of 17
  ordered-dither patterns.
*/
#include <stdlib.h>
#include <string.h>
#include "render.h"

#define SCREEN_W 400
#define SCREEN_H 240
#define NEAR_Z 0.05f
#define COORD_MAX 4000
#define MAX_PRIMS 1400
#define MAX_PTS 10
/* Gliders are drawn larger than the model so they read on a 1-bit
   400x240 screen (the original ran in a bigger colour window). */
#define GLIDER_DRAW_SCALE 1.6f

enum { PRIM_POLY = 0, PRIM_LINE, PRIM_DOT };

typedef struct {
	float depth;
	uint8_t kind, n, level, outline;
	uint8_t width;
	int16_t pts[MAX_PTS * 2];
} Prim;

static Prim prims[MAX_PRIMS];
static Prim* order[MAX_PRIMS];
static int numPrims;
int render_last_prims, render_last_area; /* stats for tests */

static LCDPattern patterns[17];
static LCDPattern skyHaze;

static const uint8_t bayer4[4][4] = {
	{ 0, 8, 2, 10 },
	{ 12, 4, 14, 6 },
	{ 3, 11, 1, 9 },
	{ 15, 7, 13, 5 },
};

void render_init(PlaydateAPI* pd)
{
	(void)pd;
	for (int L = 0; L <= 16; L++) {
		for (int y = 0; y < 8; y++) {
			uint8_t row = 0;
			for (int x = 0; x < 8; x++)
				if (bayer4[y & 3][x & 3] < L) row |= (uint8_t)(0x80 >> x);
			patterns[L][y] = row;
			patterns[L][y + 8] = 0xFF;
		}
	}
	memcpy(skyHaze, patterns[15], sizeof(skyHaze));
}

LCDColor shade_color(float b)
{
	int L = (int)(b * 16 + 0.5f);
	if (L <= 0) return kColorBlack;
	if (L >= 16) return kColorWhite;
	return (LCDColor)patterns[L];
}

static LCDColor level_color(int L)
{
	if (L <= 0) return kColorBlack;
	if (L >= 16) return kColorWhite;
	return (LCDColor)patterns[L];
}

static int to_level(float b)
{
	int L = (int)(b * 16 + 0.5f);
	return L < 0 ? 0 : L > 16 ? 16 : L;
}

/* ------------------------------------------------------------------ */
/* Camera                                                              */
/* ------------------------------------------------------------------ */

void camera_look(Camera* c, vec3 eye, vec3 focus)
{
	c->eye = eye;
	c->focus = focus;
	c->f = v3unit(v3sub(focus, eye));
	vec3 r = v3cross(c->f, v3(0, 0, 1));
	if (v3len(r) < 1e-4f) r = v3(1, 0, 0);
	c->r = v3unit(r);
	c->u = v3cross(c->r, c->f);
	c->scale = SCREEN_H * 1.1f; /* LENS_ANGLE_INVERSE */
	if (c->far <= 0) c->far = 45;
}

static inline vec3 to_cam(const Camera* c, vec3 p)
{
	vec3 d = v3sub(p, c->eye);
	return v3(v3dot(d, c->r), v3dot(d, c->u), v3dot(d, c->f));
}

static inline int16_t clampc(float v)
{
	if (v > COORD_MAX) return COORD_MAX;
	if (v < -COORD_MAX) return -COORD_MAX;
	return (int16_t)v;
}

static inline void project(const Camera* c, vec3 q, int16_t* out)
{
	float k = c->scale / q.z;
	out[0] = clampc(SCREEN_W / 2 + q.x * k);
	out[1] = clampc(SCREEN_H / 2 - q.y * k);
}

/* Clip a camera-space polygon against the near plane (Sutherland-Hodgman). */
static int clip_near(const vec3* in, int n, vec3* out)
{
	int m = 0;
	for (int i = 0; i < n; i++) {
		vec3 a = in[i], b = in[(i + 1) % n];
		int ain = a.z >= NEAR_Z, bin = b.z >= NEAR_Z;
		if (ain) out[m++] = a;
		if (ain != bin && m < MAX_PTS) {
			float t = (NEAR_Z - a.z) / (b.z - a.z);
			out[m++] = v3lerp(a, b, t);
		}
		if (m >= MAX_PTS) break;
	}
	return m;
}

static int offscreen(const int16_t* pts, int n)
{
	int l = 1, r = 1, t = 1, b = 1;
	for (int i = 0; i < n; i++) {
		int x = pts[2 * i], y = pts[2 * i + 1];
		if (x >= 0) l = 0;
		if (x < SCREEN_W) r = 0;
		if (y >= 0) t = 0;
		if (y < SCREEN_H) b = 0;
	}
	return l || r || t || b;
}

/* ------------------------------------------------------------------ */
/* Primitive buffer                                                    */
/* ------------------------------------------------------------------ */

static Prim* add_poly(const Camera* c, const vec3* world, int n, int level, int outline)
{
	if (numPrims >= MAX_PRIMS) return 0;
	vec3 cam[MAX_PTS], clipped[MAX_PTS];
	int allBehind = 1;
	float depth = 0;
	for (int i = 0; i < n; i++) {
		cam[i] = to_cam(c, world[i]);
		if (cam[i].z >= NEAR_Z) allBehind = 0;
		depth += cam[i].z;
	}
	if (allBehind) return 0;
	int m = clip_near(cam, n, clipped);
	if (m < 3) return 0;
	Prim* p = &prims[numPrims];
	for (int i = 0; i < m; i++) project(c, clipped[i], &p->pts[2 * i]);
	if (offscreen(p->pts, m)) return 0;
	p->kind = PRIM_POLY;
	p->n = (uint8_t)m;
	p->level = (uint8_t)level;
	p->outline = (uint8_t)outline;
	p->depth = depth / n;
	numPrims++;
	return p;
}

static Prim* add_line(const Camera* c, vec3 a, vec3 b, int level, int width)
{
	if (numPrims >= MAX_PRIMS) return 0;
	vec3 ca = to_cam(c, a), cb = to_cam(c, b);
	if (ca.z < NEAR_Z && cb.z < NEAR_Z) return 0;
	if (ca.z < NEAR_Z) ca = v3lerp(ca, cb, (NEAR_Z - ca.z) / (cb.z - ca.z));
	if (cb.z < NEAR_Z) cb = v3lerp(cb, ca, (NEAR_Z - cb.z) / (ca.z - cb.z));
	Prim* p = &prims[numPrims];
	project(c, ca, &p->pts[0]);
	project(c, cb, &p->pts[2]);
	if (offscreen(p->pts, 2)) return 0;
	p->kind = PRIM_LINE;
	p->n = 2;
	p->level = (uint8_t)level;
	p->width = (uint8_t)width;
	p->depth = (ca.z + cb.z) / 2;
	numPrims++;
	return p;
}

static void draw_prim(PlaydateAPI* pd, const Prim* p)
{
	if (p->kind == PRIM_POLY) {
		int coords[MAX_PTS * 2];
		for (int i = 0; i < p->n * 2; i++) coords[i] = p->pts[i];
		pd->graphics->fillPolygon(p->n, coords, level_color(p->level), kPolygonFillNonZero);
		if (p->outline) {
			for (int i = 0; i < p->n; i++) {
				int j = (i + 1) % p->n;
				pd->graphics->drawLine(coords[2 * i], coords[2 * i + 1], coords[2 * j], coords[2 * j + 1], 1,
				                       p->outline == 2 ? level_color(8) : kColorBlack);
			}
		}
	} else if (p->kind == PRIM_LINE) {
		pd->graphics->drawLine(p->pts[0], p->pts[1], p->pts[2], p->pts[3], p->width, level_color(p->level));
	} else {
		pd->graphics->fillRect(p->pts[0] - 1, p->pts[1] - 1, 3, 3, kColorBlack);
	}
}

static int cmp_depth(const void* a, const void* b)
{
	float da = (*(Prim* const*)a)->depth, db = (*(Prim* const*)b)->depth;
	return da < db ? 1 : da > db ? -1 : 0; /* far first */
}

static void flush(PlaydateAPI* pd, int sort)
{
	for (int i = 0; i < numPrims; i++) order[i] = &prims[i];
	if (sort) qsort(order, numPrims, sizeof(order[0]), cmp_depth);
	for (int i = 0; i < numPrims; i++) draw_prim(pd, order[i]);
	render_last_prims += numPrims;
	numPrims = 0;
}

/* ------------------------------------------------------------------ */
/* Lighting (CameraMan.surfaceLight)                                   */
/* ------------------------------------------------------------------ */

static float surface_light(vec3 n)
{
	static vec3 L;
	static int init = 0;
	if (!init) { L = v3unit(v3(1, 1, -3)); init = 1; }
	float d = v3dot(L, n);
	d = (-d + 1) / 2;
	return 0.5f + d * 0.5f;
}

static vec3 poly_normal(const vec3* p, int n)
{
	vec3 a = v3sub(p[1], p[0]), b = v3sub(p[n - 1], p[0]);
	return v3unit(v3cross(a, b));
}

/* ------------------------------------------------------------------ */
/* Ground                                                              */
/* ------------------------------------------------------------------ */

static void draw_ground(PlaydateAPI* pd, const Camera* c)
{
	/* Flat earth: the horizon is where view rays are level. */
	int hy;
	if (c->u.z > 1e-4f) {
		float y = SCREEN_H / 2 + c->scale * c->f.z / c->u.z;
		hy = y < -1 ? -1 : y > SCREEN_H ? SCREEN_H : (int)y;
	} else {
		hy = -1;
	}
	if (hy >= SCREEN_H) return;
	/* Bands from the horizon down: hazy far away, darker nearby. */
	int y = hy < 0 ? 0 : hy;
	pd->graphics->fillRect(0, y, SCREEN_W, SCREEN_H - y, level_color(12));
	if (hy >= 0) {
		static const int bands[][2] = { { 3, 15 }, { 6, 14 }, { 12, 13 } };
		int top = hy;
		for (int i = 0; i < 3; i++) {
			int h = bands[i][0];
			pd->graphics->fillRect(0, top, SCREEN_W, h, level_color(bands[i][1]));
			top += h;
		}
		pd->graphics->drawLine(0, hy, SCREEN_W, hy, 1, level_color(8));
	}
}

static int near_xy(const Camera* c, float x, float y, float r)
{
	float dx = x - c->eye.x, dy = y - c->eye.y;
	float lim = c->far + r;
	return dx * dx + dy * dy < lim * lim;
}

static void ground_line(const Camera* c, float x0, float y0, float x1, float y1, int level, int width)
{
	add_line(c, v3(x0, y0, 0), v3(x1, y1, 0), level, width);
}

static void draw_task_marks(const Sim* s, const Camera* c)
{
	const float radius = CLOUDBASE;
	const float dPerp = sinf(3.14159265f / 3) * radius;
	for (int i = 0; i < s->numTP; i++) {
		const TurnPoint* tp = &s->tp[i];
		if (!near_xy(c, tp->x, tp->y, radius)) {
			/* arrows may still be in range; handled below */
		} else if (!tp->hasPrev) {
			/* start line */
			ground_line(c, tp->x - dPerp * tp->dy, tp->y + dPerp * tp->dx,
			            tp->x + dPerp * tp->dy, tp->y - dPerp * tp->dx, 0, 2);
		} else if (tp->hasNext) {
			/* sector triangle */
			float ax = tp->x + radius * tp->bx - dPerp * tp->px, ay = tp->y + radius * tp->by - dPerp * tp->py;
			float bx = tp->x + radius * tp->bx + dPerp * tp->px, by = tp->y + radius * tp->by + dPerp * tp->py;
			ground_line(c, tp->x, tp->y, ax, ay, 0, 2);
			ground_line(c, ax, ay, bx, by, 0, 2);
			ground_line(c, bx, by, tp->x, tp->y, 0, 2);
		} else {
			/* finish line, perpendicular to the last leg */
			const TurnPoint* pv = &s->tp[i - 1];
			ground_line(c, tp->x - dPerp * pv->dy, tp->y + dPerp * pv->dx,
			            tp->x + dPerp * pv->dy, tp->y - dPerp * pv->dx, 0, 3);
		}
		/* arrows along the leg (TurnPoint.renderArrows) */
		if (tp->hasNext) {
			const float spacing = CLOUDBASE * 2, len = spacing * 0.3f, head = len * 0.2f;
			for (float d = 0; d < tp->distToNext; d += spacing) {
				float ax = tp->x + d * tp->dx, ay = tp->y + d * tp->dy;
				if (!near_xy(c, ax, ay, len)) continue;
				float bx = ax + len * tp->dx, by = ay + len * tp->dy;
				float cx = ax + (len - head) * tp->dx, cy = ay + (len - head) * tp->dy;
				ground_line(c, ax, ay, bx, by, 0, 1);
				ground_line(c, cx + tp->dy * head, cy - tp->dx * head, bx, by, 0, 1);
				ground_line(c, cx - tp->dy * head, cy + tp->dx * head, bx, by, 0, 1);
			}
		}
	}
}

static void draw_roads(const Sim* s, const Camera* c)
{
	for (int r = 0; r < s->numRoads; r++) {
		const Road* rd = &s->roads[r];
		for (int i = 0; i + 1 < rd->n; i++) {
			float x0 = rd->p[i][0], y0 = rd->p[i][1], x1 = rd->p[i + 1][0], y1 = rd->p[i + 1][1];
			/* split long road segments so near clipping stays accurate */
			float L = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
			int pieces = (int)(L / 4) + 1;
			for (int k = 0; k < pieces; k++) {
				float a = (float)k / pieces, b = (float)(k + 1) / pieces;
				float xa = x0 + (x1 - x0) * a, ya = y0 + (y1 - y0) * a;
				if (!near_xy(c, xa, ya, 4)) continue;
				ground_line(c, xa, ya, x0 + (x1 - x0) * b, y0 + (y1 - y0) * b, 4, 1);
			}
		}
	}
}

static void draw_triggers(const Sim* s, const Camera* c)
{
	/* Trigger.renderMe: a 7-sided ring whose size shows its strength */
	for (int i = 0; i < s->numTriggers; i++) {
		const Trigger* tr = &s->triggers[i];
		float rad = tr->strength * 0.5f;
		float dx = tr->x - c->eye.x, dy = tr->y - c->eye.y;
		if (dx * dx + dy * dy > 16 * 16) continue; /* rings clutter the horizon */
		vec3 ring[7];
		for (int k = 0; k < 7; k++) {
			float a = k * 2 * 3.14159265f / 7;
			ring[k] = v3(tr->x + rad * cosf(a), tr->y + rad * sinf(a), 0);
		}
		for (int k = 0; k < 7; k++) add_line(c, ring[k], ring[(k + 1) % 7], 4, 1);
	}
}

/* ------------------------------------------------------------------ */
/* Clouds (Cloud.Shape3d)                                               */
/* ------------------------------------------------------------------ */

static const int cloudFaces[6][4] = {
	{ 0, 4, 7, 3 }, { 2, 6, 5, 1 }, { 7, 6, 2, 3 }, { 5, 4, 0, 1 }, { 4, 5, 6, 7 }, { 0, 3, 2, 1 },
};

static void draw_cloud_shadow(const Cloud* cl, const Camera* c)
{
	vec3 p[4];
	for (int i = 0; i < 4; i++) {
		p[i] = cloud_vertex(cl, i);
		p[i].z = 0;
	}
	vec3 q[4] = { p[0], p[3], p[2], p[1] };
	add_poly(c, q, 4, 9, 0);
}

static void draw_cloud(const Cloud* cl, const Camera* c)
{
	vec3 v[8];
	for (int i = 0; i < 8; i++) v[i] = cloud_vertex(cl, i);
	vec3 centre = v3(cl->x, cl->y, cl->h + cl->r1 * 0.3f);
	for (int f = 0; f < 6; f++) {
		int bent = f == 4;
		int ntri = bent ? 2 : 1;
		for (int t = 0; t < ntri; t++) {
			vec3 p[4];
			int n;
			if (!bent) {
				for (int k = 0; k < 4; k++) p[k] = v[cloudFaces[f][k]];
				n = 4;
			} else {
				/* the top is bent: split into two triangles */
				p[0] = v[cloudFaces[f][0]];
				p[1] = v[cloudFaces[f][1 + t]];
				p[2] = v[cloudFaces[f][2 + t]];
				n = 3;
			}
			vec3 nrm = poly_normal(p, n);
			vec3 cen = p[0];
			for (int k = 1; k < n; k++) cen = v3add(cen, p[k]);
			cen = v3scale(cen, 1.0f / n);
			if (v3dot(nrm, v3sub(cen, centre)) < 0) nrm = v3scale(nrm, -1);
			if (v3dot(nrm, v3sub(c->eye, cen)) <= 0) continue; /* back face */
			float b = cl->shade * surface_light(nrm);
			if (f == 5) b *= 0.8f; /* the base is in its own shade */
			/* compress to light tones; 1-bit clouds read best bright */
			int level = to_level(0.35f + 0.65f * b);
			add_poly(c, p, n, level, 1);
		}
	}
}

/* ------------------------------------------------------------------ */
/* Gliders                                                             */
/* ------------------------------------------------------------------ */

static void glider_frame(const Glider* g, vec3* R, vec3* F, vec3* U)
{
	vec3 f = v3unit(g->v);
	vec3 r = v3cross(f, v3(0, 0, 1));
	if (v3len(r) < 1e-4f) r = v3(1, 0, 0);
	r = v3unit(r);
	vec3 u = v3cross(r, f);
	float cr = cosf(g->roll), sr = sinf(g->roll);
	*R = v3sub(v3scale(r, cr), v3scale(u, sr));
	*U = v3add(v3scale(r, sr), v3scale(u, cr));
	*F = f;
}

static void draw_glider(const Glider* g, const Camera* c, int highlight)
{
	vec3 cp = to_cam(c, g->p);
	if (cp.z < NEAR_Z || cp.z > c->far) return;

	/* tail: dashes drifting with the wind */
	for (int i = 0; i + 1 < g->tailCount; i += 2) {
		int a = (g->tailHead - 1 - i + TAIL_LEN) % TAIL_LEN;
		int b = (g->tailHead - 2 - i + TAIL_LEN) % TAIL_LEN;
		add_line(c, g->tail[a], g->tail[b], 6, 1);
	}

	if (cp.z > 9) { /* too far for polygons to read: a dot */
		if (numPrims < MAX_PRIMS) {
			Prim* p = &prims[numPrims];
			project(c, cp, p->pts);
			if (!offscreen(p->pts, 1)) {
				p->kind = PRIM_DOT;
				p->n = 1;
				p->depth = cp.z;
				numPrims++;
			}
		}
	} else {
		const GliderType* t = &gliderTypes[g->type];
		vec3 R, F, U;
		glider_frame(g, &R, &F, &U);
		for (int i = 0; i < t->numPolys; i++) {
			const GliderPoly* gp = &t->polys[i];
			vec3 w[4];
			for (int k = 0; k < gp->n; k++)
				w[k] = v3add(g->p, v3scale(v3add(v3scale(R, gp->p[k][0]),
				                         v3add(v3scale(F, gp->p[k][1]), v3scale(U, gp->p[k][2]))), GLIDER_DRAW_SCALE));
			vec3 n = poly_normal(w, gp->n);
			if (n.z < 0) n = v3scale(n, -1); /* double sided: light the upper side */
			float b = gp->shade * surface_light(n);
			add_poly(c, w, gp->n, to_level(b), gp->shade > 0.3f ? 1 : 0);
			/* ground shadow, when close enough to help judge height */
			if (gp->shadow && cp.z < 5 && !g->landed) {
				vec3 sh[4];
				for (int k = 0; k < gp->n; k++) sh[k] = v3(w[k].x, w[k].y, 0);
				Prim* p = add_poly(c, sh, gp->n, 3, 0);
				if (p) p->depth = 1e6f; /* shadows sit on the ground: draw first */
			}
		}
	}

	/* mark the player's glider with a caret when it is small */
	if (highlight && cp.z > 3 && numPrims < MAX_PRIMS) {
		vec3 top = v3add(g->p, v3(0, 0, 0.0f));
		vec3 ct = to_cam(c, top);
		if (ct.z > NEAR_Z) {
			int16_t s[2];
			project(c, ct, s);
			Prim* p = &prims[numPrims];
			int y = s[1] - 6;
			int16_t pts[6] = { (int16_t)(s[0] - 4), (int16_t)(y - 6), (int16_t)(s[0] + 4), (int16_t)(y - 6), s[0], (int16_t)y };
			memcpy(p->pts, pts, sizeof(pts));
			if (!offscreen(p->pts, 3)) {
				p->kind = PRIM_POLY;
				p->n = 3;
				p->level = 0;
				p->outline = 0;
				p->depth = -1; /* on top */
				numPrims++;
			}
		}
	}
}

/* ------------------------------------------------------------------ */

void render_world(PlaydateAPI* pd, const Sim* s, const Camera* cam, int highlight)
{
	render_last_prims = 0;
	pd->graphics->clear(kColorWhite);
	draw_ground(pd, cam);

	/* ground layer, unsorted */
	numPrims = 0;
	draw_triggers(s, cam);
	draw_roads(s, cam);
	draw_task_marks(s, cam);
	for (int i = 0; i < MAX_CLOUDS; i++) {
		const Cloud* cl = &s->clouds[i];
		if (!cl->alive || cl->r0 < 0.05f) continue;
		float dx = cl->x - cam->eye.x, dy = cl->y - cam->eye.y;
		if (dx * dx + dy * dy < 22 * 22) draw_cloud_shadow(cl, cam);
	}
	flush(pd, 0);

	/* things in the air, depth sorted */
	for (int i = 0; i < MAX_CLOUDS; i++) {
		const Cloud* cl = &s->clouds[i];
		if (!cl->alive || cl->r1 < 0.02f) continue;
		vec3 cc = to_cam(cam, v3(cl->x, cl->y, cl->h + cl->r1 * 0.3f));
		float rad = cl->r1 * 1.5f + 1;
		if (cc.z < -rad || cc.z > cam->far + rad) continue;
		/* cull outside a generous frustum */
		float zz = cc.z > 0.5f ? cc.z : 0.5f;
		if (fabsf(cc.x) - rad > zz * 1.0f || fabsf(cc.y) - rad > zz * 0.7f) continue;
		if (cam->wireClouds) {
			vec3 v[8];
			for (int k = 0; k < 8; k++) v[k] = cloud_vertex(cl, k);
			for (int k = 0; k < 4; k++) {
				add_line(cam, v[k], v[(k + 1) % 4], 4, 1);
				add_line(cam, v[4 + k], v[4 + (k + 1) % 4], 0, 1);
			}
		} else {
			draw_cloud(cl, cam);
		}
	}
	for (int i = 0; i < s->numGliders; i++) {
		const Glider* g = &s->gliders[i];
		if (!g->used || (i == 0 && !s->userActive)) continue;
		draw_glider(g, cam, i == highlight);
	}
	flush(pd, 1);
}
