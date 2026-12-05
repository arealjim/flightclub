/*
  sim.h — the Flight Club world: task, thermals, clouds and gliders.

  This code is covered by the GNU General Public License v2.
  A C port of Dan Burton's Flight Club (Copyright 2001-2003 Dan Burton
  <danb@dircon.co.uk>), paraglider shape and networking by Artem
  Nikulchev. Resurrected at github.com/Wingman4l7/flightclub.

  This file has no Playdate dependency: the model can be run and tested
  on any host with a C compiler (see tests/sim_test.c).

  Units are those of the original: 1 distance unit = 0.5 km, cloudbase
  is 3 units (1500 m), and 1 model time unit passes per real second.
*/
#ifndef FC_SIM_H
#define FC_SIM_H

#include <stdint.h>
#include "vec.h"

#define CLOUDBASE       3.0f
#define LIFT_UNIT       0.08f
#define HEXAGON         (CLOUDBASE * 7)
#define LIFE_TIME_UNIT  15.0f

#define MAX_TURNPOINTS  8
#define MAX_TRIGGERS    (4 * 4 * 6)
#define MAX_CLOUDS      320
#define MAX_GLIDERS     16
#define MAX_ROADS       4
#define MAX_ROAD_PTS    8
#define TAIL_LEN        24

enum { TYPE_PARA = 0, TYPE_HANG = 1, TYPE_SAIL = 2, NUM_TYPES = 3 };

typedef struct {
	const char* name;
	float turnRadius;
	float polar[2][2]; /* {speed, sink} at slow and fast speed */
	int numPolys;
	const struct GliderPoly* polys;
} GliderType;

typedef struct GliderPoly {
	int n;          /* 3 or 4 */
	int shadow;     /* casts a ground shadow */
	float shade;    /* 0 = black .. 1 = white */
	float p[4][3];  /* local frame: x right, y forward, z up */
} GliderPoly;

extern const GliderType gliderTypes[NUM_TYPES];

typedef struct {
	float x, y;
	float sx, sy;          /* a point inside the sector (x_, y_) */
	float dx, dy;          /* unit direction to the next turn point */
	float bx, by;          /* sector bisector */
	float px, py;          /* perpendicular to the bisector */
	float distToNext, distFromStart;
	int hasNext, hasPrev;
} TurnPoint;

typedef struct {
	float x, y, strength, cycle, duration, phase, next;
} Trigger;

typedef struct {
	int alive;
	uint32_t serial;       /* bumps each time the slot is reused */
	float x, y, h, size;
	float slopeX, slopeY;
	float liftMax, thermalR, coreR;
	float t0, age, grow, mature, decay;
	float r0, r1;
	float tc[4], ts[4], lc[4], ls[4]; /* precomputed trig for the shape */
	float shade;           /* bigger clouds are darker */
} Cloud;

enum { AI_NONE = 0, AI_TARGET, AI_CLOUD };

typedef struct {
	int used;
	int type;
	int isAI;
	int id;
	vec3 p, v;             /* position, unit velocity */
	float speed;
	int iP;                /* index on the polar */
	float nextTurn;        /* <0 left, >0 right, magnitude = tightness */
	float roll;
	vec3 air;              /* wind + lift */
	int landed;
	float timeFlying;
	int nextTP;
	int finished;
	float timeFinished;
	/* tail */
	vec3 tail[TAIL_LEN];
	int tailHead, tailCount;
	float tailTimer;
	/* AI state */
	int aiMode;
	float target[2];
	int grounded;          /* allow for wind drift when heading to target */
	int cloud;
	uint32_t cloudSerial;
	int tryLater;
	int finalGlide;
	float tSearch;
} Glider;

typedef struct {
	int n;
	float p[MAX_ROAD_PTS][2];
} Road;

typedef struct Sim {
	float t;               /* model time */
	float windX, windY;
	uint32_t rng;          /* triggers (deterministic, like Java Random(0)) */
	uint32_t rngShape;     /* cloud shapes */

	int numTP;
	TurnPoint tp[MAX_TURNPOINTS];

	int numTriggers;
	Trigger triggers[MAX_TRIGGERS];

	Cloud clouds[MAX_CLOUDS];
	int cloudsInUse;
	int cloudsDropped;     /* pool full events (should stay 0) */

	int numRoads;
	Road roads[MAX_ROADS];

	int numGliders;        /* glider 0 is the player */
	Glider gliders[MAX_GLIDERS];
	int userActive;        /* the player has launched */
} Sim;

/* Builds the default task (Dan's "default" task: a triangle with
   hexagonal flatland thermals and two roads) and the AI gaggle. */
void sim_init(Sim* s, int numPara, int numHang, int numSail);

/* Advances the model by dt (model time units). */
void sim_step(Sim* s, float dt);

/* (Re)launches the player with a glider type, and restarts the race:
   every AI takes off again from the start line. */
void sim_launch_user(Sim* s, int type);
void sim_launch_ais(Sim* s);
void sim_retire_user(Sim* s);   /* back to spectating */

/* Player controls */
void sim_user_turn(Sim* s, float turn);    /* -1..1 */
void sim_user_speed(Sim* s, int fast);     /* 0 = best glide, 1 = fast */

/* Queries */
float sim_lift_at(const Sim* s, vec3 p);
float sim_distance_flown(const Sim* s, const Glider* g);
float sim_total_distance(const Sim* s);
int   sim_rank(const Sim* s, int gi, int* outOf);
int   cloud_alive(const Cloud* c);
vec3  cloud_vertex(const Cloud* c, int i); /* 0..3 base, 4..7 top */
float glider_vario(const Glider* g);       /* climb rate incl. lift */

/* Course-aligned chase camera of the original (GliderTask.getEye/Focus) */
void glider_chase_camera(const Sim* s, const Glider* g, vec3* eye, vec3* focus);

#endif
