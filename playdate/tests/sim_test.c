/*
  sim_test.c — runs the Flight Club model headless on the host.

  Usage: sim_test [seconds] [-v]
  Checks that thermals exist, AI pilots climb in them and progress round
  the task, the cloud pool never overflows, the model is deterministic,
  and a player who flies straight glides down at the polar's glide angle.
  Exit 0 = all checks pass.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/sim.h"

static int fails = 0;
#define CHECK(cond, ...) do { if (cond) { printf("  ok    "); } else { printf("  FAIL  "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static uint32_t hash_sim(const Sim* s)
{
	uint32_t h = 2166136261u;
	for (int i = 0; i < s->numGliders; i++) {
		const Glider* g = &s->gliders[i];
		const float f[4] = { g->p.x, g->p.y, g->p.z, g->timeFlying };
		const unsigned char* b = (const unsigned char*)f;
		for (size_t k = 0; k < sizeof(f); k++) { h ^= b[k]; h *= 16777619u; }
	}
	return h;
}

int main(int argc, char** argv)
{
	float seconds = argc > 1 ? (float)atof(argv[1]) : 1500;
	int verbose = argc > 2 && strcmp(argv[2], "-v") == 0;
	const float dt = 1.0f / 30;
	static Sim s, s2;

	printf("Flight Club sim test: %.0f model seconds at 30 Hz\n", seconds);

	sim_init(&s, 3, 3, 3);
	CHECK(s.numTriggers == 96, "96 thermal triggers (got %d)", s.numTriggers);
	CHECK(s.cloudsInUse > 40, "clouds already in the sky at t=0 (got %d)", s.cloudsInUse);
	CHECK(s.numGliders == 10, "player + 9 AI gliders (got %d)", s.numGliders);
	printf("        task distance %.1f units = %.1f km\n", sim_total_distance(&s), sim_total_distance(&s) / 2);

	sim_launch_ais(&s);
	float maxZ[MAX_GLIDERS] = { 0 }, maxClimb[MAX_GLIDERS] = { 0 };
	float landedAt[MAX_GLIDERS] = { 0 };
	int minClouds = 1 << 30, maxClouds = 0;
	int steps = (int)(seconds / dt);
	for (int k = 0; k < steps; k++) {
		sim_step(&s, dt);
		if (s.cloudsInUse < minClouds) minClouds = s.cloudsInUse;
		if (s.cloudsInUse > maxClouds) maxClouds = s.cloudsInUse;
		for (int i = 1; i < s.numGliders; i++) {
			Glider* g = &s.gliders[i];
			if (g->p.z > maxZ[i]) maxZ[i] = g->p.z;
			float vz = glider_vario(g);
			if (vz > maxClimb[i]) maxClimb[i] = vz;
			if (g->landed && landedAt[i] == 0) landedAt[i] = s.t;
		}
		if (verbose && k % (30 * 60) == 0) {
			printf("  t=%5.0f clouds=%3d ", s.t, s.cloudsInUse);
			for (int i = 1; i < s.numGliders; i++)
				printf(" %c%d:%.1f/%.0f", gliderTypes[s.gliders[i].type].name[0], s.gliders[i].nextTP,
				       s.gliders[i].p.z, sim_distance_flown(&s, &s.gliders[i]));
			printf("\n");
		}
	}

	int climbers = 0, pastTP1 = 0, finishers = 0;
	printf("        glider       maxZ  climb  TPs  dist   state\n");
	for (int i = 1; i < s.numGliders; i++) {
		Glider* g = &s.gliders[i];
		if (maxZ[i] > CLOUDBASE * 0.75f + 0.2f) climbers++;
		if (g->nextTP >= 2) pastTP1++;
		if (g->finished) finishers++;
		printf("        %-11s  %.2f  %.3f  %d    %5.1f  %s",
		       gliderTypes[g->type].name, maxZ[i], maxClimb[i], g->nextTP - 1,
		       sim_distance_flown(&s, g), g->finished ? "GOAL" : g->landed ? "landed" : "flying");
		if (g->finished) printf(" in %.0f", g->timeFinished);
		else if (g->landed) printf(" at t=%.0f", landedAt[i]);
		printf("\n");
	}
	printf("        clouds in use: min %d max %d, dropped %d\n", minClouds, maxClouds, s.cloudsDropped);
	CHECK(s.cloudsDropped == 0, "cloud pool never full");
	CHECK(minClouds > 30, "the sky never empties (min %d clouds)", minClouds);
	CHECK(climbers >= 5, "AI pilots climb in thermals (%d of 9 rose above launch height)", climbers);
	CHECK(pastTP1 >= 3, "AI pilots round turn point 1 (%d of 9)", pastTP1);
	CHECK(finishers >= 2, "AI pilots complete the task (%d of 9 reached goal)", finishers);

	/* determinism */
	sim_init(&s2, 3, 3, 3);
	sim_launch_ais(&s2);
	for (int k = 0; k < steps; k++) sim_step(&s2, dt);
	CHECK(hash_sim(&s) == hash_sim(&s2), "deterministic: two runs end in the same state");

	/* straight glide in still air: the player flies a known polar */
	sim_init(&s2, 0, 0, 0);
	for (int i = 0; i < MAX_CLOUDS; i++) s2.clouds[i].alive = 0;
	s2.numTriggers = 0;
	s2.windX = s2.windY = 0;
	sim_launch_user(&s2, TYPE_HANG);
	vec3 p0 = s2.gliders[0].p;
	int n = 0;
	while (!s2.gliders[0].landed && n < 30 * 600) { sim_step(&s2, dt); n++; }
	vec3 p1 = s2.gliders[0].p;
	float glide = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y)) / p0.z;
	float want = gliderTypes[TYPE_HANG].polar[0][0] / -gliderTypes[TYPE_HANG].polar[0][1];
	CHECK(s2.gliders[0].landed, "player glider lands in still air (after %.0f s)", n * dt);
	CHECK(glide > want * 0.97f && glide < want * 1.03f, "glide ratio %.2f matches polar %.2f", glide, want);

	/* turning: full right for 0.2 s turns clockwise by 0.2/turnRadius = 1 rad */
	sim_init(&s2, 0, 0, 0);
	for (int i = 0; i < MAX_CLOUDS; i++) s2.clouds[i].alive = 0;
	s2.numTriggers = 0;
	sim_launch_user(&s2, TYPE_PARA);
	vec3 v0 = s2.gliders[0].v;
	for (int k = 0; k < 6; k++) { sim_user_turn(&s2, 1); sim_step(&s2, dt); }
	vec3 v1 = s2.gliders[0].v;
	float cross = v0.x * v1.y - v0.y * v1.x;
	CHECK(cross < 0, "right turn is clockwise seen from above");
	CHECK(s2.gliders[0].roll > 0.05f, "glider banks into the turn (roll %.2f)", s2.gliders[0].roll);

	printf(fails ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", fails);
	return fails ? 1 : 0;
}
