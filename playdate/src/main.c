/*
  main.c — Flight Club for Playdate: game states, controls, HUD, sound.

  This code is covered by the GNU General Public License v2.
  A port of Flight Club by the late Dan Burton (2001-2003), with
  networking and paraglider by Artem Nikulchev, resurrected by
  Wingman4l7 at github.com/Wingman4l7/flightclub.

  Controls (see README-playdate.md):
    d-pad left/right   bank while held
    crank              set and hold a bank (a quarter turn = full bank)
    d-pad up / down    fast / best-glide speed
    A                  change camera
    B (hold)           4x time
*/
#include <stdio.h>
#include <string.h>
#include "pd_api.h"
#include "sim.h"
#include "render.h"

static PlaydateAPI* pd;
static Sim sim;
static Camera cam;
static LCDFont *fontSmall, *fontMid, *fontBig;

enum { ST_TITLE, ST_FLY, ST_DONE };
enum { CAM_CHASE, CAM_PILOT, CAM_PLAN, CAM_GAGGLE, NUM_CAMS };
static const char* camNames[NUM_CAMS] = { "Chase", "Pilot", "Plan", "Gaggle" };

static int state = ST_TITLE;
static int pickType = TYPE_HANG;
static int camMode = CAM_CHASE;
static int gaggleIdx = 1;
static float cutT = 0;         /* seconds since the last camera cut */
static vec3 camEye, camFocus;
static int camInit = 0;
static float demoTimer = 0;
static float crankBank = 0;    /* -1..1, set with the crank */
static int soundOn = 1;
static float beepTimer = 0;
static float doneTimer = 0;
static PDSynth* vario;
static PDMenuItem *camItem, *soundItem;

#define DT (1.0f / 30)

/* ------------------------------------------------------------------ */

static LCDFont* load_font(const char* path)
{
	const char* err = NULL;
	LCDFont* f = pd->graphics->loadFont(path, &err);
	if (!f) pd->system->error("Couldn't load font %s: %s", path, err);
	return f;
}

static void text(LCDFont* f, const char* s, int x, int y)
{
	pd->graphics->setFont(f);
	pd->graphics->drawText(s, strlen(s), kASCIIEncoding, x, y);
}

static int text_w(LCDFont* f, const char* s)
{
	return pd->graphics->getTextWidth(f, s, strlen(s), kASCIIEncoding, 0);
}

static void text_box(LCDFont* f, const char* s, int x, int y, int center)
{
	int w = text_w(f, s), h = pd->graphics->getFontHeight(f);
	if (center) x -= w / 2;
	pd->graphics->fillRect(x - 4, y - 2, w + 8, h + 4, kColorWhite);
	pd->graphics->drawRect(x - 4, y - 2, w + 8, h + 4, kColorBlack);
	text(f, s, x, y);
}

/* ------------------------------------------------------------------ */
/* Camera (XCCameraMan)                                                */
/* ------------------------------------------------------------------ */

static void cut(void) { cutT = 0; }

static const Glider* gaggle_glider(void)
{
	for (int k = 0; k < sim.numGliders; k++) {
		int i = 1 + (gaggleIdx - 1 + k) % (sim.numGliders - 1);
		if (!sim.gliders[i].landed || k == sim.numGliders - 2) { gaggleIdx = i; return &sim.gliders[i]; }
	}
	return &sim.gliders[1];
}

static void next_gaggle(void)
{
	gaggleIdx = 1 + (gaggleIdx % (sim.numGliders - 1));
	gaggle_glider();
	cut();
}

static void camera_target(vec3* eye, vec3* focus)
{
	const Glider* me = &sim.gliders[0];
	int mode = state == ST_TITLE ? CAM_GAGGLE : camMode;
	const Glider* g = mode == CAM_GAGGLE ? gaggle_glider() : me;
	switch (mode) {
	case CAM_PILOT: {
		vec3 h = v3unit(v3(g->v.x, g->v.y, 0));
		*eye = v3add(g->p, v3(h.x * 0.12f, h.y * 0.12f, 0.03f));
		*focus = v3add(g->p, v3(h.x * 2, h.y * 2, g->v.z * 2 - 0.15f));
		break;
	}
	case CAM_PLAN:
		*eye = v3add(g->p, v3(0, -2.5f, 9));
		*focus = g->p;
		break;
	default:
		glider_chase_camera(&sim, g, eye, focus);
	}
}

static void update_camera(float realDt)
{
	vec3 e, f;
	camera_target(&e, &f);
	cutT += realDt;
	if (!camInit) { camEye = e; camFocus = f; camInit = 1; }
	/* a smooth cut that locks on after ~1.5 s (CameraMan's CUT_RAMP) */
	float a = cutT / 1.5f;
	float k = a >= 1 ? 1 : 0.06f + 0.94f * a * a;
	camEye = v3lerp(camEye, e, k);
	camFocus = v3lerp(camFocus, f, k);
	cam.far = 45;
	cam.wireClouds = state != ST_TITLE && camMode == CAM_PLAN;
	camera_look(&cam, camEye, camFocus);
}

/* ------------------------------------------------------------------ */
/* Menu                                                                */
/* ------------------------------------------------------------------ */

static void menu_camera(void* ud)
{
	(void)ud;
	camMode = pd->system->getMenuItemValue(camItem);
	if (camMode == CAM_GAGGLE) next_gaggle();
	cut();
}

static void menu_sound(void* ud)
{
	(void)ud;
	soundOn = pd->system->getMenuItemValue(soundItem);
}

static void menu_restart(void* ud)
{
	(void)ud;
	sim_retire_user(&sim);
	state = ST_TITLE;
	cut();
}

/* ------------------------------------------------------------------ */
/* HUD                                                                 */
/* ------------------------------------------------------------------ */

static void fmt_time(char* buf, size_t n, float modelTime)
{
	/* the original: model time / 2 = minutes */
	int mins = (int)(modelTime / 2);
	snprintf(buf, n, "%d:%02d", mins / 60, mins % 60);
}

static const char* ordinal(int n)
{
	if (n % 100 >= 11 && n % 100 <= 13) return "th";
	switch (n % 10) { case 1: return "st"; case 2: return "nd"; case 3: return "rd"; }
	return "th";
}

static void draw_compass(const Glider* g, int cx, int cy, int r)
{
	pd->graphics->fillEllipse(cx - r, cy - r, 2 * r, 2 * r, 0, 360, kColorWhite);
	pd->graphics->drawEllipse(cx - r, cy - r, 2 * r, 2 * r, 1, 0, 360, kColorBlack);
	text(fontSmall, "N", cx - 3, cy - r + 1);
	/* heading */
	vec3 h = v3unit(v3(g->v.x, g->v.y, 0));
	pd->graphics->drawLine(cx, cy, cx + (int)(h.x * (r - 3)), cy - (int)(h.y * (r - 3)), 2, kColorBlack);
	/* bearing to the next turn point: a filled dot on the ring */
	const TurnPoint* tp = &sim.tp[g->nextTP];
	vec3 b = v3unit(v3(tp->x - g->p.x, tp->y - g->p.y, 0));
	int bx = cx + (int)(b.x * (r - 4)), by = cy - (int)(b.y * (r - 4));
	pd->graphics->fillEllipse(bx - 3, by - 3, 7, 7, 0, 360, kColorBlack);
}

static void draw_hud(void)
{
	const Glider* g = &sim.gliders[0];
	char line1[64], line2[64], t[16];
	float km = sim_distance_flown(&sim, g) / 2;
	float total = sim_total_distance(&sim) / 2;
	int outOf, rank = sim_rank(&sim, 0, &outOf);
	fmt_time(t, sizeof(t), g->timeFlying);
	snprintf(line1, sizeof(line1), "%.1f/%.0f km   %d m", (double)km, (double)total, (int)(g->p.z * 500));
	snprintf(line2, sizeof(line2), "%s   %d%s of %d   %s", t, rank, ordinal(rank), outOf,
	         g->iP ? "FAST" : "GLIDE");
	pd->graphics->fillRect(0, 0, 178, 30, kColorWhite);
	pd->graphics->drawRect(-1, -1, 179, 31, kColorBlack);
	text(fontSmall, line1, 4, 2);
	text(fontSmall, line2, 4, 15);

	/* vario bar: +-5 m/s */
	float vz = glider_vario(g) * 1000.0f / 60.0f; /* units/model-s -> m/s */
	int bx = 384, by = 50, bh = 120, mid = by + bh / 2;
	pd->graphics->fillRect(bx, by, 12, bh, kColorWhite);
	pd->graphics->drawRect(bx, by, 12, bh, kColorBlack);
	pd->graphics->drawLine(bx - 3, mid, bx + 14, mid, 1, kColorBlack);
	int len = (int)(vz / 5.0f * (bh / 2));
	if (len > bh / 2) len = bh / 2;
	if (len < -bh / 2) len = -bh / 2;
	if (len > 0) pd->graphics->fillRect(bx + 2, mid - len, 8, len, kColorBlack);
	else if (len < 0) pd->graphics->fillRect(bx + 2, mid, 8, -len, shade_color(0.5f));
	char vs[16];
	snprintf(vs, sizeof(vs), "%+.1f", (double)vz);
	int w = text_w(fontSmall, vs);
	pd->graphics->fillRect(398 - w - 2, by + bh + 3, w + 3, 13, kColorWhite);
	text(fontSmall, vs, 398 - w, by + bh + 4);

	/* compass + bank */
	draw_compass(g, 24, 214, 20);
	int bank = (int)(g->nextTurn * 24);
	pd->graphics->fillRect(50, 226, 52, 9, kColorWhite);
	pd->graphics->drawRect(50, 226, 52, 9, kColorBlack);
	pd->graphics->drawLine(76, 224, 76, 236, 1, kColorBlack);
	if (bank > 0) pd->graphics->fillRect(76, 228, bank, 5, kColorBlack);
	else if (bank < 0) pd->graphics->fillRect(76 + bank, 228, -bank, 5, kColorBlack);
}

static void draw_title(void)
{
	pd->graphics->fillRect(60, 22, 280, 84, kColorWhite);
	pd->graphics->drawRect(60, 22, 280, 84, kColorBlack);
	pd->graphics->drawRect(62, 24, 276, 80, kColorBlack);
	const char* title = "FLIGHT CLUB";
	pd->graphics->setFont(fontBig);
	text(fontBig, title, 200 - text_w(fontBig, title) / 2, 30);
	const char* sub = "cross-country gliding, after Dan Burton";
	text(fontSmall, sub, 200 - text_w(fontSmall, sub) / 2, 58);
	char pick[64];
	snprintf(pick, sizeof(pick), "<  %s  >", gliderTypes[pickType].name);
	text(fontMid, pick, 200 - text_w(fontMid, pick) / 2, 76);

	char info[96];
	const GliderType* t = &gliderTypes[pickType];
	snprintf(info, sizeof(info), "glide %.0f:1   turn %s   race %.0f km round 3 turn points",
	         (double)(t->polar[0][0] / -t->polar[0][1]),
	         t->turnRadius < 0.25f ? "tight" : t->turnRadius < 0.35f ? "medium" : "wide",
	         (double)(sim_total_distance(&sim) / 2));
	text_box(fontSmall, info, 200, 190, 1);
	text_box(fontSmall, "A  take off      left/right  choose wing", 200, 216, 1);
}

static void draw_done(void)
{
	const Glider* g = &sim.gliders[0];
	char a[64], b[64], t[16];
	int outOf, rank = sim_rank(&sim, 0, &outOf);
	if (g->finished) {
		fmt_time(t, sizeof(t), g->timeFinished);
		snprintf(a, sizeof(a), "GOAL!  in %s", t);
	} else {
		snprintf(a, sizeof(a), "Landed after %.1f km", (double)(sim_distance_flown(&sim, g) / 2));
	}
	snprintf(b, sizeof(b), "%d%s of %d", rank, ordinal(rank), outOf);
	pd->graphics->fillRect(90, 70, 220, 82, kColorWhite);
	pd->graphics->drawRect(90, 70, 220, 82, kColorBlack);
	pd->graphics->drawRect(92, 72, 216, 78, kColorBlack);
	text(fontMid, a, 200 - text_w(fontMid, a) / 2, 80);
	text(fontMid, b, 200 - text_w(fontMid, b) / 2, 102);
	if (doneTimer > 1.0f) {
		const char* c = "A  new flight     B  watch on";
		text(fontSmall, c, 200 - text_w(fontSmall, c) / 2, 130);
	}
}

/* ------------------------------------------------------------------ */
/* Sound: the vario beeps faster and higher in stronger lift           */
/* ------------------------------------------------------------------ */

static void update_vario(float realDt)
{
	if (!soundOn || state != ST_FLY) return;
	float vz = glider_vario(&sim.gliders[0]);
	if (vz <= 0.01f) { beepTimer = 0; return; }
	beepTimer -= realDt;
	if (beepTimer <= 0) {
		float freq = 600 + vz * 3000;
		pd->sound->synth->playNote(vario, freq, 0.35f, 0.07f, 0);
		float iv = 0.5f - vz * 1.6f;
		beepTimer = iv < 0.13f ? 0.13f : iv;
	}
}

/* ------------------------------------------------------------------ */

static void launch(void)
{
	sim_launch_user(&sim, pickType);
	sim_launch_ais(&sim);
	crankBank = 0;
	state = ST_FLY;
	camMode = CAM_CHASE;
	pd->system->setMenuItemValue(camItem, camMode);
	cut();
}

static int update(void* ud)
{
	(void)ud;
	PDButtons cur, pushed, released;
	pd->system->getButtonState(&cur, &pushed, &released);
	(void)released;
	float crank = pd->system->isCrankDocked() ? 0 : pd->system->getCrankChange();
	int steps = 1;

	if (state == ST_TITLE) {
		if (pushed & kButtonLeft) pickType = (pickType + NUM_TYPES - 1) % NUM_TYPES;
		if (pushed & kButtonRight) pickType = (pickType + 1) % NUM_TYPES;
		if (pushed & kButtonA) launch();
		else if (pushed & kButtonB) next_gaggle();
		demoTimer += DT;
		if (demoTimer > 14) { demoTimer = 0; next_gaggle(); }
		if (cur & kButtonB) steps = 4;
	} else if (state == ST_FLY) {
		Glider* me = &sim.gliders[0];
		/* crank: a bank setpoint, a quarter turn for full bank */
		crankBank += crank / 90.0f;
		if (crankBank > 1) crankBank = 1;
		if (crankBank < -1) crankBank = -1;
		float turn = crankBank;
		if (cur & kButtonLeft) { turn = -1; crankBank = 0; }
		if (cur & kButtonRight) { turn = 1; crankBank = 0; }
		if (turn > -0.06f && turn < 0.06f) turn = 0;
		sim_user_turn(&sim, turn);
		if (pushed & kButtonUp) sim_user_speed(&sim, 1);
		if (pushed & kButtonDown) sim_user_speed(&sim, 0);
		if (pushed & kButtonA) {
			camMode = (camMode + 1) % NUM_CAMS;
			if (camMode == CAM_GAGGLE) next_gaggle();
			pd->system->setMenuItemValue(camItem, camMode);
			cut();
		}
		if (cur & kButtonB) steps = 4;
		if (me->landed || me->finished) {
			state = ST_DONE;
			doneTimer = 0;
		}
	} else { /* ST_DONE */
		doneTimer += DT;
		if (doneTimer > 1.0f && (pushed & kButtonA)) {
			sim_retire_user(&sim);
			state = ST_TITLE;
			cut();
		} else if (doneTimer > 1.0f && (pushed & kButtonB)) {
			camMode = CAM_GAGGLE;
			next_gaggle();
		}
		if (sim.gliders[0].finished && !sim.gliders[0].landed) {
			/* keep gliding after goal; the player can still steer */
			sim_user_turn(&sim, crankBank);
		}
	}

	for (int i = 0; i < steps; i++) sim_step(&sim, DT);

	update_camera(DT);
	render_world(pd, &sim, &cam, (state == ST_TITLE || camMode == CAM_GAGGLE) ? -1 : 0);

	if (state == ST_TITLE) {
		draw_title();
	} else {
		draw_hud();
		if (camMode != CAM_CHASE) {
			char m[48];
			if (camMode == CAM_GAGGLE)
				snprintf(m, sizeof(m), "%s: %s %d", camNames[camMode], gliderTypes[sim.gliders[gaggleIdx].type].name, gaggleIdx);
			else
				snprintf(m, sizeof(m), "%s view", camNames[camMode]);
			text_box(fontSmall, m, 396 - text_w(fontSmall, m), 4, 0);
		}
		if (steps > 1) text_box(fontSmall, ">> 4x", 200, 4, 1);
		if (state == ST_DONE) draw_done();
	}
	update_vario(DT);
#ifdef FC_SHOW_FPS
	pd->system->drawFPS(190, 228);
#endif
	return 1;
}

#ifdef _WINDLL
__declspec(dllexport)
#endif
int eventHandler(PlaydateAPI* playdate, PDSystemEvent event, uint32_t arg)
{
	(void)arg;
	if (event == kEventInit) {
		pd = playdate;
		fontSmall = load_font("/System/Fonts/Roobert-10-Bold.pft");
		fontMid = load_font("/System/Fonts/Asheville-Sans-14-Bold.pft");
		fontBig = load_font("/System/Fonts/Roobert-20-Medium.pft");
		render_init(pd);
		pd->display->setRefreshRate(30);
		pd->system->setCrankSoundsDisabled(1);

		vario = pd->sound->synth->newSynth();
		pd->sound->synth->setWaveform(vario, kWaveformSquare);
		pd->sound->synth->setAttackTime(vario, 0.005f);
		pd->sound->synth->setReleaseTime(vario, 0.03f);

		camItem = pd->system->addOptionsMenuItem("camera", camNames, NUM_CAMS, menu_camera, NULL);
		soundItem = pd->system->addCheckmarkMenuItem("vario", 1, menu_sound, NULL);
		pd->system->addMenuItem("new flight", menu_restart, NULL);

		sim_init(&sim, 3, 3, 3);
		sim_launch_ais(&sim);
		/* let the sky and the gaggle get going behind the title */
		for (int i = 0; i < 30 * 8; i++) sim_step(&sim, DT);
		pd->system->setUpdateCallback(update, pd);
	}
	return 0;
}
