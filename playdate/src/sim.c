/*
  sim.c — the Flight Club world model (part of Flight Club for Playdate)

  This code is covered by the GNU General Public License v2.
  A C port of Dan Burton's Flight Club, Copyright 2001-2003 Dan Burton
  <danb@dircon.co.uk>. Paraglider shape by Artem Nikulchev.

  Each function names the Java class/method it was ported from, so the
  two can be read side by side. Behaviour is kept faithful to v3.02.09
  except where a comment says otherwise.
*/
#include <string.h>
#include "sim.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ------------------------------------------------------------------ */
/* Glider types: hangglider.txt, paraglider.txt, sailplane.txt         */
/* ------------------------------------------------------------------ */

#define WING 0.62f   /* "aaaaaa" */
#define PILOT 0.08f  /* "ffff00" — drawn dark so the pilot reads in 1-bit */

static const GliderPoly hangPolys[] = {
	{ 4, 1, WING, { { 0.0f, 0.015f, 0.024f }, { 0.15f, -0.045f, 0.047f }, { 0.15f, -0.075f, 0.038f }, { 0.0f, -0.015f, 0.015f } } },
	{ 4, 1, WING, { { 0.0f, 0.015f, 0.024f }, { 0.0f, -0.015f, 0.015f }, { -0.15f, -0.075f, 0.038f }, { -0.15f, -0.045f, 0.047f } } },
	{ 4, 0, PILOT, { { 0.008f, -0.05f, 0.015f }, { 0.008f, 0.0f, 0.015f }, { -0.008f, 0.0f, 0.015f }, { -0.008f, -0.05f, 0.015f } } },
	{ 4, 0, PILOT, { { -0.008f, 0.0f, 0.0f }, { -0.008f, 0.0f, 0.015f }, { 0.008f, 0.0f, 0.015f }, { 0.008f, 0.0f, 0.0f } } },
	{ 4, 0, PILOT, { { 0.008f, 0.0f, 0.0f }, { 0.008f, -0.05f, 0.015f }, { -0.008f, -0.05f, 0.015f }, { -0.008f, 0.0f, 0.0f } } },
};

static const GliderPoly paraPolys[] = {
	{ 4, 1, WING, { { 0.0f, 0.03f, 0.15f }, { 0.025f, 0.03f, 0.15f }, { 0.025f, 0.0f, 0.14f }, { 0.0f, 0.0f, 0.14f } } },
	{ 4, 1, WING, { { 0.025f, 0.03f, 0.15f }, { 0.08f, 0.024f, 0.14f }, { 0.08f, 0.003f, 0.13f }, { 0.025f, 0.0f, 0.14f } } },
	{ 4, 1, WING, { { 0.08f, 0.024f, 0.14f }, { 0.1f, 0.02f, 0.12f }, { 0.1f, 0.009f, 0.11f }, { 0.08f, 0.003f, 0.13f } } },
	{ 4, 1, WING, { { 0.0f, 0.03f, 0.15f }, { -0.025f, 0.03f, 0.15f }, { -0.025f, 0.0f, 0.14f }, { 0.0f, 0.0f, 0.14f } } },
	{ 4, 1, WING, { { -0.025f, 0.03f, 0.15f }, { -0.08f, 0.024f, 0.14f }, { -0.08f, 0.003f, 0.13f }, { -0.025f, 0.0f, 0.14f } } },
	{ 4, 1, WING, { { -0.08f, 0.024f, 0.14f }, { -0.1f, 0.02f, 0.12f }, { -0.1f, 0.009f, 0.11f }, { -0.08f, 0.003f, 0.13f } } },
	{ 4, 0, PILOT, { { 0.008f, 0.0f, 0.025f }, { 0.008f, 0.035f, 0.0f }, { -0.008f, 0.035f, 0.0f }, { -0.008f, 0.0f, 0.025f } } },
	{ 4, 0, PILOT, { { -0.008f, 0.01f, 0.0f }, { -0.008f, 0.035f, 0.0f }, { 0.008f, 0.035f, 0.0f }, { 0.008f, 0.01f, 0.0f } } },
	{ 4, 0, PILOT, { { 0.008f, 0.01f, 0.0f }, { 0.008f, 0.0f, 0.025f }, { -0.008f, 0.0f, 0.025f }, { -0.008f, 0.01f, 0.0f } } },
	/* paraglider lines, so the canopy and pilot read as one craft */
	{ 3, 0, PILOT, { { 0.0f, 0.01f, 0.025f }, { 0.1f, 0.015f, 0.11f }, { 0.09f, 0.015f, 0.11f } } },
	{ 3, 0, PILOT, { { 0.0f, 0.01f, 0.025f }, { -0.1f, 0.015f, 0.11f }, { -0.09f, 0.015f, 0.11f } } },
};

static const GliderPoly sailPolys[] = {
	{ 4, 1, WING, { { 0.0f, 0.0f, 0.015f }, { 0.12f, 0.0f, 0.027f }, { 0.12f, -0.022f, 0.023f }, { 0.0f, -0.024f, 0.011f } } },
	{ 4, 1, WING, { { 0.12f, 0.0f, 0.027f }, { 0.24f, 0.0f, 0.062f }, { 0.24f, -0.019f, 0.059f }, { 0.12f, -0.022f, 0.023f } } },
	{ 4, 1, WING, { { -0.12f, 0.0f, 0.027f }, { 0.0f, 0.0f, 0.015f }, { 0.0f, -0.024f, 0.011f }, { -0.12f, -0.022f, 0.023f } } },
	{ 4, 1, WING, { { -0.24f, 0.0f, 0.062f }, { -0.12f, 0.0f, 0.027f }, { -0.12f, -0.022f, 0.023f }, { -0.24f, -0.019f, 0.059f } } },
	{ 4, 1, WING, { { -0.036f, -0.071f, 0.047f }, { 0.036f, -0.071f, 0.047f }, { 0.036f, -0.083f, 0.047f }, { -0.036f, -0.083f, 0.047f } } },
	{ 4, 0, WING, { { 0.0f, -0.06f, 0.011f }, { 0.0f, -0.071f, 0.047f }, { 0.0f, -0.083f, 0.047f }, { 0.0f, -0.072f, 0.011f } } },
	{ 4, 0, PILOT, { { 0.008f, 0.0f, 0.015f }, { 0.008f, 0.05f, 0.0f }, { -0.008f, 0.05f, 0.0f }, { -0.008f, 0.0f, 0.015f } } },
	{ 4, 0, PILOT, { { -0.008f, 0.0f, 0.0f }, { -0.008f, 0.05f, 0.0f }, { 0.008f, 0.05f, 0.0f }, { 0.008f, 0.0f, 0.0f } } },
	{ 4, 0, PILOT, { { 0.008f, 0.0f, 0.0f }, { 0.008f, 0.0f, 0.015f }, { -0.008f, 0.0f, 0.015f }, { -0.008f, 0.0f, 0.0f } } },
	/* fuselage boom to the tail (the original's tail floats free) */
	{ 4, 0, PILOT, { { 0.004f, -0.0f, 0.008f }, { 0.004f, -0.072f, 0.011f }, { -0.004f, -0.072f, 0.011f }, { -0.004f, 0.0f, 0.008f } } },
};

const GliderType gliderTypes[NUM_TYPES] = {
	{ "Paraglider", 0.2f, { { 0.4f, -0.057f }, { 0.6f, -0.15f } }, sizeof(paraPolys) / sizeof(paraPolys[0]), paraPolys },
	{ "Hang glider", 0.3f, { { 0.5f, -0.062f }, { 0.75f, -0.15f } }, sizeof(hangPolys) / sizeof(hangPolys[0]), hangPolys },
	{ "Sailplane", 0.4f, { { 0.8f, -0.067f }, { 1.2f, -0.15f } }, sizeof(sailPolys) / sizeof(sailPolys[0]), sailPolys },
};

/* ------------------------------------------------------------------ */
/* Random numbers. Fixed seeds keep the model deterministic, like the  */
/* original's `new Random(0)` for triggers.                            */
/* ------------------------------------------------------------------ */

static float rnd01(uint32_t* st)
{
	uint32_t x = *st;
	x ^= x << 13; x ^= x >> 17; x ^= x << 5;
	*st = x;
	return (x >> 8) * (1.0f / 16777216.0f);
}

static float rnd_range(uint32_t* st, float lo, float hi) { return lo + (hi - lo) * rnd01(st); }

static float rnd_gauss(uint32_t* st)
{
	float u1 = rnd01(st), u2 = rnd01(st);
	if (u1 < 1e-7f) u1 = 1e-7f;
	return sqrtf(-2.0f * logf(u1)) * cosf(2.0f * (float)M_PI * u2);
}

/* ------------------------------------------------------------------ */
/* Turn points (TurnPoint, TurnPointManager)                            */
/* ------------------------------------------------------------------ */

static void task_link(Sim* s)
{
	for (int i = 0; i < s->numTP; i++) {
		TurnPoint* tp = &s->tp[i];
		tp->hasNext = i < s->numTP - 1;
		tp->hasPrev = i > 0;
		tp->dx = tp->dy = tp->distToNext = 0;
		if (tp->hasNext) { /* calcLine */
			TurnPoint* n = &s->tp[i + 1];
			float dx = n->x - tp->x, dy = n->y - tp->y;
			float d = sqrtf(dx * dx + dy * dy);
			tp->distToNext = d;
			tp->dx = dx / d;
			tp->dy = dy / d;
		}
	}
	float d = 0;
	for (int i = 0; i < s->numTP; i++) {
		TurnPoint* tp = &s->tp[i];
		tp->distFromStart = d;
		d += tp->distToNext;
		tp->sx = tp->x; tp->sy = tp->y;
		tp->bx = tp->by = tp->px = tp->py = 0;
		if (tp->hasPrev) { /* calcSector */
			TurnPoint* p = &s->tp[i - 1];
			vec3 b = v3unit(v3(p->dx - tp->dx, p->dy - tp->dy, 0));
			tp->bx = b.x; tp->by = b.y;
			tp->px = -b.y; tp->py = b.x;  /* (0,0,1) x bisect */
			tp->sx = tp->x + b.x;
			tp->sy = tp->y + b.y;
		}
	}
}

static int tp_in_sector(const TurnPoint* tp, vec3 p)
{
	vec3 r = v3unit(v3(p.x - tp->x, p.y - tp->y, 0));
	float dot = r.x * tp->bx + r.y * tp->by;
	if (tp->hasNext) return dot >= cosf((float)M_PI / 3);
	return dot >= 0; /* finish line */
}

float sim_total_distance(const Sim* s)
{
	float t = 0;
	for (int i = 0; i < s->numTP - 1; i++) t += s->tp[i].distToNext;
	return t;
}

/* ------------------------------------------------------------------ */
/* Clouds (Cloud, Cloud.LifeCycle, Cloud.Shape3d)                       */
/* ------------------------------------------------------------------ */

int cloud_alive(const Cloud* c) { return c->alive; }

static float lifespan_for(float size) { return LIFE_TIME_UNIT * size * 3; }

static int cloud_decaying(const Cloud* c) { return c->age > c->mature; }
static int cloud_active(const Cloud* c) { return c->age < c->mature + (c->decay - c->mature) / 2; }
static int cloud_active_in(const Cloud* c, float t) { return c->age + t <= c->mature; }

static float cloud_lift_fudge(const Cloud* c)
{
	if (c->age > c->decay) return 0;
	if (c->age < c->mature) return 1;
	return 1 - (c->age - c->mature) * 2 / (c->decay - c->mature);
}

static void cloud_set_radius(Cloud* c)
{
	float fn, age = c->age;
	if (age == 0) age = c->grow / 100;
	if (age < c->grow) fn = sqrtf(age / c->grow);
	else if (age <= c->mature) fn = 1;
	else if (age <= c->decay) {
		float f = 1 - (age - c->mature) / (c->decay - c->mature);
		fn = sqrtf(f > 0 ? f : 0);
	} else fn = 0;
	c->r1 = fn * c->size;
	if (!cloud_decaying(c)) {
		c->r0 = c->r1;
	} else {
		fn = 2 * (fn - 0.5f);
		if (fn < 0.01f) fn = 0.01f;
		c->r0 = c->r1 * fn;
	}
}

static float cloud_x_at(const Cloud* c, float z) { return c->x - (c->h - z) * c->slopeX; }
static float cloud_y_at(const Cloud* c, float z) { return c->y - (c->h - z) * c->slopeY; }

vec3 cloud_vertex(const Cloud* c, int i)
{
	vec3 p;
	if (i < 4) {
		p = v3(c->r0 * c->tc[i], c->r0 * c->ts[i], 0);
	} else {
		int q = i - 4;
		p = v3(c->r1 * c->lc[q] * c->tc[q], c->r1 * c->lc[q] * c->ts[q], c->r1 * c->ls[q]);
		p.x += c->slopeX * p.z; /* wind blows cloud tops downwind */
		p.y += c->slopeY * p.z;
	}
	return v3(p.x + c->x, p.y + c->y, p.z + c->h);
}

static void make_cloud(Sim* s, float x, float y, float size, float lifeSpan, float age)
{
	int slot = -1;
	for (int i = 0; i < MAX_CLOUDS; i++)
		if (!s->clouds[i].alive) { slot = i; break; }
	if (slot < 0) { s->cloudsDropped++; return; }

	Cloud* c = &s->clouds[slot];
	uint32_t serial = c->serial + 1;
	memset(c, 0, sizeof(*c));
	c->serial = serial;
	c->alive = 1;
	c->x = x; c->y = y; c->h = CLOUDBASE; c->size = size;
	c->liftMax = size * LIFT_UNIT;
	c->thermalR = size / 2;
	c->coreR = c->thermalR / 3;
	/* setWind: thermals lean downwind, 1:1 at WIND_MAX = 1 */
	c->slopeX = s->windX > 1 ? 1 : s->windX;
	c->slopeY = s->windY > 1 ? 1 : s->windY;
	/* LifeCycle */
	c->grow = lifeSpan / 3;
	c->mature = c->grow + lifeSpan / 3;
	c->decay = lifeSpan;
	c->t0 = s->t - age;
	c->age = age;
	/* Shape3d.setAngles */
	for (int q = 0; q < 4; q++) {
		float lower = q * (float)M_PI / 2;
		float th = rnd_range(&s->rngShape, lower, lower + 0.9f * (float)M_PI / 2);
		float la = rnd_range(&s->rngShape, 0.4f * (float)M_PI / 2, 0.7f * (float)M_PI / 2);
		c->tc[q] = cosf(th); c->ts[q] = sinf(th);
		c->lc[q] = cosf(la); c->ls[q] = sinf(la);
	}
	/* setColor: bigger clouds are darker */
	c->shade = 1.0f - (size > 1 ? (size - 1) * 10.0f / 255.0f : 0);
	cloud_set_radius(c);
	s->cloudsInUse++;
}

static void cloud_tick(Sim* s, Cloud* c, float dt)
{
	c->age = s->t - c->t0;
	if (c->age > c->decay || c->age < 0) {
		c->alive = 0;
		s->cloudsInUse--;
		return;
	}
	c->x += s->windX * dt;
	c->y += s->windY * dt;
	cloud_set_radius(c);
}

static int cloud_contains(const Cloud* c, vec3 p)
{
	float cx = cloud_x_at(c, p.z), cy = cloud_y_at(c, p.z);
	return !(p.x > cx + c->thermalR || p.x < cx - c->thermalR ||
	         p.y > cy + c->thermalR || p.y < cy - c->thermalR);
}

static float cloud_lift(const Cloud* c, vec3 p)
{
	if (p.z >= c->h) return 0; /* no cloud flying */
	float dx = cloud_x_at(c, p.z) - p.x, dy = cloud_y_at(c, p.z) - p.y;
	float r = sqrtf(dx * dx + dy * dy);
	float lm = cloud_decaying(c) ? cloud_lift_fudge(c) * c->liftMax : c->liftMax;
	if (r >= c->thermalR) return 0;
	if (r > c->coreR) return lm * (1 - (r - c->coreR) / (c->thermalR - c->coreR));
	return lm;
}

/* GliderManager.setLift: the first lift source containing p */
float sim_lift_at(const Sim* s, vec3 p)
{
	for (int i = 0; i < MAX_CLOUDS; i++) {
		const Cloud* c = &s->clouds[i];
		if (c->alive && cloud_contains(c, p)) return cloud_lift(c, p);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Triggers (Trigger, Task.flatLand)                                   */
/* ------------------------------------------------------------------ */

static void add_trigger(Sim* s, float x, float y)
{
	Trigger* tr = &s->triggers[s->numTriggers++];
	tr->x = x; tr->y = y;
	/* gaussian area with mean 4 and sd 2 */
	float a = 4.0f + rnd_gauss(&s->rng) * 2.0f;
	if (a < 0.5f) a = 0.5f;
	tr->strength = sqrtf(a);
	tr->cycle = lifespan_for(tr->strength);
	tr->duration = 1.0f;
	tr->phase = rnd01(&s->rng) * tr->cycle;
}

static void flat_land(Sim* s, float x0, float y0)
{
	float y1 = y0 + HEXAGON, x1 = x0 + HEXAGON, dh = HEXAGON / 6;
	add_trigger(s, x0 + HEXAGON / 2, y0 + dh);
	add_trigger(s, x0 + HEXAGON / 2, y1 - dh);
	add_trigger(s, x0 + dh, y0 + 2 * dh);
	add_trigger(s, x0 + dh, y1 - 2 * dh);
	add_trigger(s, x1 - dh, y0 + 2 * dh);
	add_trigger(s, x1 - dh, y1 - 2 * dh);
}

/* Trigger.wakeUp: initNextCycle + existingClouds */
static void trigger_wake(Sim* s, Trigger* tr)
{
	float t = s->t;
	tr->next = tr->phase;
	if (t > tr->phase) {
		int n = (int)floorf((t - tr->phase) / tr->cycle);
		tr->next += (n + 1) * tr->cycle;
	}
	float life = lifespan_for(tr->strength);
	float tb = tr->next - tr->cycle;
	while (t - tb < life) {
		float age = t - tb;
		make_cloud(s, tr->x + age * s->windX, tr->y + age * s->windY,
		           tr->strength, tr->duration * tr->cycle, age);
		tb -= tr->cycle;
	}
}

static void trigger_tick(Sim* s, Trigger* tr)
{
	if (s->t >= tr->next) {
		if (tr->strength >= 0.1f)
			make_cloud(s, tr->x, tr->y, tr->strength, tr->duration * tr->cycle, 0);
		tr->next += tr->cycle;
	}
}

/* ------------------------------------------------------------------ */
/* Gliders (Particle, MovingBody, Glider, GliderTask)                  */
/* ------------------------------------------------------------------ */

static void glider_scale_vxy(Glider* g)
{
	float l0 = sqrtf(g->v.x * g->v.x + g->v.y * g->v.y);
	float l1 = sqrtf(1 - g->v.z * g->v.z);
	if (l0 > 0) { g->v.x *= l1 / l0; g->v.y *= l1 / l0; }
}

static void glider_set_polar(Glider* g)
{
	const GliderType* t = &gliderTypes[g->type];
	g->speed = t->polar[g->iP][0];
	g->v.z = t->polar[g->iP][1] / g->speed;
	glider_scale_vxy(g);
}

static void glider_land(Glider* g) /* hitTheSpuds */
{
	g->speed = 0;
	g->nextTurn = 0;
	g->v.z = 0;
	glider_scale_vxy(g);
	g->landed = 1;
	if (g->p.z < 0) g->p.z = 0;
}

static void tail_reset(Glider* g)
{
	g->tailHead = 0;
	g->tailCount = 0;
	g->tailTimer = 0;
}

static float glider_sink(const Glider* g) { return gliderTypes[g->type].polar[g->iP][1]; }
static float glider_speed(const Glider* g) { return gliderTypes[g->type].polar[g->iP][0]; }
static float glider_glide_angle(const Glider* g) { return glider_speed(g) / -glider_sink(g); }

float glider_vario(const Glider* g)
{
	if (g->landed) return 0;
	return g->speed * g->v.z + g->air.z;
}

static void ai_make_decision(Sim* s, Glider* g);

/* Glider.takeOff(true): spread out across the start line */
static void glider_take_off(Sim* s, Glider* g)
{
	const TurnPoint* tp = &s->tp[0];
	float off = (g->id - 5) * 0.5f;
	g->p = v3(tp->x + off * tp->dy, tp->y - off * tp->dx, CLOUDBASE * 0.75f);
	g->v = v3(tp->dx, tp->dy, 0);
	g->landed = 0;
	g->iP = 0;
	glider_set_polar(g);
	g->nextTurn = 0;
	g->roll = 0;
	g->timeFlying = 0;
	g->nextTP = 1;
	g->finished = 0;
	g->timeFinished = 0;
	g->aiMode = AI_NONE;
	g->cloud = -1;
	g->tryLater = 0;
	g->finalGlide = 0;
	g->tSearch = s->t;
	tail_reset(g);
	if (g->isAI) ai_make_decision(s, g);
}

static void glider_init(Glider* g, int type, int id, int isAI)
{
	memset(g, 0, sizeof(*g));
	g->used = 1;
	g->type = type;
	g->id = id;
	g->isAI = isAI;
	g->landed = 1;
	g->cloud = -1;
	g->v = v3(0, 1, 0);
}

/* MovingBody.updateRoll */
static void glider_update_roll(Glider* g, float dt)
{
	const float rollMax = (float)M_PI / 4;
	float turnRadius = gliderTypes[g->type].turnRadius;
	float rate = (g->speed / turnRadius) * rollMax;
	if (g->speed == 0) rate = rollMax;
	if (g->nextTurn != 0) {
		g->roll += g->nextTurn * rate * dt;
		if (g->roll > rollMax) g->roll = rollMax;
		if (g->roll < -rollMax) g->roll = -rollMax;
	} else if (g->roll != 0) {
		float d = rate * dt;
		if (g->roll > d) g->roll -= d;
		else if (g->roll < -d) g->roll += d;
		else g->roll = 0;
	}
}

/* Particle.makeTurn: rotate v about z; > 0 turns right (clockwise) */
static void glider_make_turn(Glider* g, float dt)
{
	float sH = sqrtf(g->v.x * g->v.x + g->v.y * g->v.y);
	if (sH == 0) return;
	float a = sH * dt / gliderTypes[g->type].turnRadius * g->nextTurn;
	float c = cosf(a), sn = sinf(a);
	float vx = c * g->v.x + sn * g->v.y;
	float vy = -sn * g->v.x + c * g->v.y;
	g->v.x = vx;
	g->v.y = vy;
}

static void glider_tail_tick(Sim* s, Glider* g, float dt)
{
	/* the tail drifts with the wind (Tail.tick) */
	for (int i = 0; i < g->tailCount; i++) {
		int k = (g->tailHead - 1 - i + TAIL_LEN) % TAIL_LEN;
		g->tail[k].x += g->air.x * dt;
		g->tail[k].y += g->air.y * dt;
	}
	g->tailTimer += dt;
	if (g->tailTimer >= 0.1f || g->tailCount == 0) {
		g->tailTimer = 0;
		g->tail[g->tailHead] = g->p;
		g->tailHead = (g->tailHead + 1) % TAIL_LEN;
		if (g->tailCount < TAIL_LEN) g->tailCount++;
	}
	(void)s;
}

float sim_distance_flown(const Sim* s, const Glider* g)
{
	if (g->finished) return sim_total_distance(s);
	const TurnPoint* tp = &s->tp[g->nextTP - 1];
	float d = (g->p.x - tp->x) * tp->dx + (g->p.y - tp->y) * tp->dy;
	return d + tp->distFromStart;
}

/* ------------------------------------------------------------------ */
/* AI (GliderAI, MovementManager, Node.search)                         */
/* ------------------------------------------------------------------ */

/* GliderAI.onTrack: unit heading to the next turn point, allowing for wind */
static vec3 ai_on_track(const Sim* s, const Glider* g)
{
	const TurnPoint* tp = &s->tp[g->nextTP];
	vec3 r = v3(tp->sx - g->p.x, tp->sy - g->p.y, 0);
	float t = v3len(r) / glider_speed(g);
	r = v3(tp->sx - g->air.x * t - g->p.x, tp->sy - g->air.y * t - g->p.y, 0);
	return v3unit(r);
}

#define AI_REACH 0.5f

/* Node.search: the strongest active cloud within glide and in the sector */
static int ai_search_in(const Sim* s, const Glider* g, float reach, float cosSector)
{
	vec3 onTrack = ai_on_track(s, g);
	float glideAngle = glider_glide_angle(g);
	float speed = glider_speed(g);
	float liftMax = 0;
	int found = -1;
	for (int i = 0; i < MAX_CLOUDS; i++) {
		const Cloud* c = &s->clouds[i];
		if (!c->alive || !cloud_active(c)) continue;
		vec3 r = v3(c->x - g->p.x, c->y - g->p.y, 0);
		float d = v3len(r);
		/* PORT CHANGE: the original accepted any cloud within the full
		   glide (p.z * glideAngle), so pilots flew 20+ units to arrive at
		   ground level. We keep half the height in reserve. */
		if (d > g->p.z * glideAngle * reach) continue;
		r = v3unit(r);
		if (v3dot(r, onTrack) < cosSector) continue;
		if (!cloud_active_in(c, d / speed)) continue;
		if (c->liftMax > liftMax) { liftMax = c->liftMax; found = i; }
	}
	return found;
}

/* PORT CHANGE: the original searched only a +-45 degree cone towards the
   next turn point; with nothing there the AI glided to the ground. We
   widen the cone, and when low look in every direction. */
static int ai_search(const Sim* s, const Glider* g)
{
	int ci = ai_search_in(s, g, AI_REACH, cosf((float)M_PI / 4));
	if (ci < 0) ci = ai_search_in(s, g, 0.7f, 0.0f);
	if (ci < 0 && g->p.z < CLOUDBASE * 0.5f) ci = ai_search_in(s, g, 0.9f, -1.0f);
	return ci;
}

static void ai_set_target(Sim* s, Glider* g, float x, float y, int grounded)
{
	(void)s;
	g->aiMode = AI_TARGET;
	g->target[0] = x;
	g->target[1] = y;
	g->grounded = grounded;
	g->cloud = -1;
}

static void ai_set_cloud(Sim* s, Glider* g, int ci)
{
	g->aiMode = AI_CLOUD;
	g->cloud = ci;
	g->cloudSerial = s->clouds[ci].serial;
	g->grounded = 0;
}

static const Cloud* ai_cloud(const Sim* s, const Glider* g)
{
	if (g->aiMode != AI_CLOUD || g->cloud < 0) return 0;
	const Cloud* c = &s->clouds[g->cloud];
	if (!c->alive || c->serial != g->cloudSerial) return 0;
	return c;
}

static void ai_make_decision(Sim* s, Glider* g)
{
	int ci = ai_search(s, g);
	g->tSearch = s->t;
	if (ci < 0) {
		const TurnPoint* tp = &s->tp[g->nextTP];
		ai_set_target(s, g, tp->sx, tp->sy, 1);
		g->tryLater = 1;
		return;
	}
	ai_set_cloud(s, g, ci);
}

static void ai_review_decision(Sim* s, Glider* g)
{
	int ci = ai_search(s, g);
	g->tSearch = s->t;
	if (ci < 0) return;
	const Cloud* cur = ai_cloud(s, g);
	if (!cur || s->clouds[ci].liftMax > cur->liftMax) ai_set_cloud(s, g, ci);
}

/* MovementManager.headTowards: cross product says left or right */
static float ai_head_towards(Glider* g, float x, float y, float dt)
{
	float ds = sqrtf(g->v.x * g->v.x + g->v.y * g->v.y);
	float r = gliderTypes[g->type].turnRadius;
	vec3 u;
	if (!g->grounded) {
		u = v3(x - g->p.x, y - g->p.y, 0);
	} else {
		float t = v3len(v3(x - g->p.x, y - g->p.y, 0)) / ds;
		u = v3(x - g->air.x * t - g->p.x, y - g->air.y * t - g->p.y, 0);
	}
	vec3 v = v3(g->v.x, g->v.y, 0);
	float d = v3len(u);
	if (d < r / 4) {
		if (g->aiMode == AI_TARGET) g->aiMode = AI_NONE; /* we are there */
		return 0;
	}
	if (v3dot(u, v) / (ds * d) > 0.99f) return 0;
	vec3 c = v3cross(v, u);
	float sn = v3len(c) / (ds * d);
	float sin1 = ds * dt / r;
	if (sn <= sin1 * 2 && sn >= -sin1 * 2) {
		if (c.z > 0) sn = -sn;
		float rr = ds / sn;
		return r / rr;
	}
	return c.z > 0 ? -1.0f : 1.0f;
}

/* MovementManager.circleAround */
static float ai_circle_around(Glider* g, float x, float y, float dt)
{
	vec3 r = v3(g->p.x - x, g->p.y - y, 0);
	float d = v3len(r);
	float tR = gliderTypes[g->type].turnRadius;
	float ds = sqrtf(g->v.x * g->v.x + g->v.y * g->v.y);
	if (d > tR * 3) return ai_head_towards(g, x, y, dt);
	vec3 cr = v3cross(r, g->v);
	float dperp = v3len(cr) / ds;
	float dot = v3dot(r, g->v);
	if (cr.z >= 0) {
		if (dot > 0) return -1;
		return dperp <= tR ? 0 : -1;
	}
	if (d < tR) return -1;
	return dot > 0 ? -1 : 1;
}

static float ai_next_move(Sim* s, Glider* g, float dt)
{
	if (g->aiMode == AI_TARGET) return ai_head_towards(g, g->target[0], g->target[1], dt);
	if (g->aiMode == AI_CLOUD) {
		const Cloud* c = ai_cloud(s, g);
		if (c) return ai_circle_around(g, cloud_x_at(c, g->p.z), cloud_y_at(c, g->p.z), dt);
	}
	return 0;
}

/* GliderAI.withinGlide */
static int ai_within_glide(const Sim* s, const Glider* g, float x, float y)
{
	vec3 u = v3scale(ai_on_track(s, g), glider_speed(g));
	u.x += g->air.x;
	u.y += g->air.y;
	u.z = 0;
	float ga = v3len(u) / -glider_sink(g);
	float d = v3len(v3(x - g->p.x, y - g->p.y, 0));
	return d <= g->p.z * ga;
}

/* GliderAI.tickAI */
static void ai_tick(Sim* s, Glider* g)
{
	float t = s->t;
	if (g->finalGlide) return;
	const TurnPoint* tp = &s->tp[g->nextTP];
	if (!tp->hasNext && ai_within_glide(s, g, tp->x, tp->y)) {
		ai_set_target(s, g, tp->sx, tp->sy, 1);
		g->finalGlide = 1;
		return;
	}
	if (g->aiMode == AI_CLOUD) {
		const Cloud* c = ai_cloud(s, g);
		if (!c || cloud_decaying(c)) { ai_make_decision(s, g); return; }
	}
	/* PORT CHANGE: stop and circle when we blunder into strong lift on
	   the way somewhere (the original flew straight through it). */
	if (g->air.z > -glider_sink(g) * 2 && g->p.z < CLOUDBASE - 0.3f) {
		for (int i = 0; i < MAX_CLOUDS; i++) {
			const Cloud* c = &s->clouds[i];
			if (c->alive && i != g->cloud && cloud_active(c) && !cloud_decaying(c) && cloud_contains(c, g->p)) {
				ai_set_cloud(s, g, i);
				g->tryLater = 0;
				g->tSearch = t;
				return;
			}
		}
	}
	if (g->p.z + 0.05f >= CLOUDBASE && t > g->tSearch + 1.0f) { /* at base */
		ai_make_decision(s, g);
		return;
	}
	if (g->tryLater) {
		if (t > g->tSearch + 1.0f) {
			g->tryLater = 0;
			ai_make_decision(s, g);
		}
		return;
	}
	if (t > g->tSearch + 1.0f) ai_review_decision(s, g);
}

/* ------------------------------------------------------------------ */
/* The tick                                                            */
/* ------------------------------------------------------------------ */

static void glider_tick(Sim* s, Glider* g, float dt)
{
	if (!g->used) return;
	if (g->isAI && !g->landed) g->nextTurn = ai_next_move(s, g, dt);

	/* Glider.tick: motion due to the air */
	if (!g->landed) {
		g->p.x += g->air.x * dt;
		g->p.y += g->air.y * dt;
		g->p.z += g->air.z * dt;
		if (g->p.z <= 0) glider_land(g);
		g->timeFlying += dt;
	}
	/* MovingBody.tick + Particle.tick: roll, turn, move */
	glider_update_roll(g, dt);
	if (g->nextTurn != 0) glider_make_turn(g, dt);
	float ds = g->speed * dt;
	g->p = v3add(g->p, v3scale(g->v, ds));
	if (g->p.z <= 0 && !g->landed) glider_land(g);
	glider_tail_tick(s, g, dt);

	/* GliderTask.checkSector */
	if (!g->landed && !g->finished) {
		const TurnPoint* tp = &s->tp[g->nextTP];
		if (tp_in_sector(tp, g->p)) {
			if (tp->hasNext) {
				g->nextTP++;
				if (g->isAI) ai_make_decision(s, g);
			} else {
				/* The original re-stamped the finish time every tick
				   while in the finish sector; we stamp it once. */
				g->finished = 1;
				g->timeFinished = g->timeFlying;
			}
		}
	}
	if (g->isAI && !g->landed) ai_tick(s, g);
}

void sim_step(Sim* s, float dt)
{
	s->t += dt;
	for (int i = 0; i < MAX_CLOUDS; i++)
		if (s->clouds[i].alive) cloud_tick(s, &s->clouds[i], dt);
	for (int i = 0; i < s->numTriggers; i++) trigger_tick(s, &s->triggers[i]);
	/* GliderManager.tick: wind + lift for each glider */
	for (int i = 0; i < s->numGliders; i++) {
		Glider* g = &s->gliders[i];
		if (!g->used) continue;
		g->air = v3(s->windX, s->windY, g->landed ? 0 : sim_lift_at(s, g->p));
	}
	for (int i = 0; i < s->numGliders; i++) {
		if (i == 0 && !s->userActive) continue;
		glider_tick(s, &s->gliders[i], dt);
	}
}

/* ------------------------------------------------------------------ */
/* Setup (Task(), GliderManager)                                       */
/* ------------------------------------------------------------------ */

void sim_init(Sim* s, int numPara, int numHang, int numSail)
{
	memset(s, 0, sizeof(*s));
	s->rng = 0x9E3779B9u;
	s->rngShape = 0x2545F491u;

	/* Task(): the default task */
	float x = CLOUDBASE * 10;
	float xs[] = { x, x, 2 * x, x };
	float ys[] = { x, 2 * x, 1.5f * x, x };
	s->numTP = 4;
	for (int i = 0; i < 4; i++) { s->tp[i].x = xs[i]; s->tp[i].y = ys[i]; }
	task_link(s);
	s->windX = 0.1f;
	s->windY = 0.1f;
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++) flat_land(s, i * HEXAGON, j * HEXAGON);

	float r1[][2] = { { 0, 0 }, { 0.8f * x, x }, { x, 2 * x }, { 2 * x, 4 * x } };
	float r2[][2] = { { 0, x }, { x, 1.4f * x }, { 2 * x, 1.2f * x }, { 3 * x, 2 * x }, { 4 * x, 2 * x } };
	s->numRoads = 2;
	s->roads[0].n = 4;
	memcpy(s->roads[0].p, r1, sizeof(r1));
	s->roads[1].n = 5;
	memcpy(s->roads[1].p, r2, sizeof(r2));

	for (int i = 0; i < s->numTriggers; i++) trigger_wake(s, &s->triggers[i]);

	/* glider 0 is the player; AIs get ids 1..n like the original */
	s->numGliders = 1;
	glider_init(&s->gliders[0], TYPE_HANG, 0, 0);
	int nums[3] = { numPara, numHang, numSail };
	for (int type = 0; type < 3; type++)
		for (int j = 0; j < nums[type] && s->numGliders < MAX_GLIDERS; j++) {
			glider_init(&s->gliders[s->numGliders], type, s->numGliders, 1);
			s->numGliders++;
		}
}

void sim_launch_ais(Sim* s)
{
	for (int i = 1; i < s->numGliders; i++) glider_take_off(s, &s->gliders[i]);
}

void sim_launch_user(Sim* s, int type)
{
	Glider* g = &s->gliders[0];
	glider_init(g, type, 0, 0);
	glider_take_off(s, g);
	s->userActive = 1;
}

void sim_retire_user(Sim* s) { s->userActive = 0; }

void sim_user_turn(Sim* s, float turn)
{
	Glider* g = &s->gliders[0];
	if (g->landed) return;
	if (turn > 1) turn = 1;
	if (turn < -1) turn = -1;
	g->nextTurn = turn;
}

void sim_user_speed(Sim* s, int fast)
{
	Glider* g = &s->gliders[0];
	if (g->landed) return;
	int iP = fast ? 1 : 0;
	if (iP != g->iP) {
		g->iP = iP;
		glider_set_polar(g);
	}
}

int sim_rank(const Sim* s, int gi, int* outOf)
{
	const Glider* me = &s->gliders[gi];
	float mine = sim_distance_flown(s, me);
	int rank = 1, n = 0;
	for (int i = 0; i < s->numGliders; i++) {
		const Glider* g = &s->gliders[i];
		if (!g->used || (i == 0 && !s->userActive)) continue;
		n++;
		if (i == gi) continue;
		if (g->finished && me->finished) {
			if (g->timeFinished < me->timeFinished) rank++;
		} else if (g->finished || sim_distance_flown(s, g) > mine) {
			rank++;
		}
	}
	if (outOf) *outOf = n;
	return rank;
}

void glider_chase_camera(const Sim* s, const Glider* g, vec3* eye, vec3* focus)
{
	/* PORT CHANGE: the original looked ~18 degrees down at the glider
	   (focus z = 0.5 + (z - 0.5) * 0.6), which on a 400x240 screen leaves
	   a thin strip of sky. We look ~11 degrees down so the clouds you
	   are racing for stay in view. */
	int k = g->nextTP > 0 ? g->nextTP - 1 : 0;
	const TurnPoint* tp = &s->tp[k];
	float ez = g->p.z + 0.5f;
	if (ez > CLOUDBASE - 0.3f) ez = CLOUDBASE - 0.3f;
	if (ez < 0.15f) ez = 0.15f;
	float fz = g->p.z - 0.1f;
	if (fz < 0) fz = 0;
	*focus = v3(g->p.x + tp->dx * 1.0f, g->p.y + tp->dy * 1.0f, fz);
	*eye = v3(g->p.x - tp->dx * 2.0f, g->p.y - tp->dy * 2.0f, ez);
}
