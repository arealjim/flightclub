/*
  frame_dump.c — runs the real game (main.c, render.c, sim.c) against a
  stand-in Playdate API that rasterises into a 400x240 1-bit buffer, and
  writes chosen frames as PNG. Text is drawn as grey bars (no fonts).

  Usage: frame_dump <outdir> <script>
  Script: whitespace-separated commands, one per frame unless noted:
    w<N>   wait N frames, no buttons        (e.g. w60)
    L R U D A B   press-and-hold that button for one frame
    h<btns><N>  hold buttons for N frames   (e.g. hR30, hAB2)
    s<name>     save the current frame to <outdir>/<name>.png
    t           print timing of the last frame
  Build: see Makefile target `frames`.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <zlib.h>
#include "pd_api.h"

#define W 400
#define H 240
static uint8_t fb[H][W]; /* 0 black, 1 white */

static int eventHandler_called;
extern int eventHandler(PlaydateAPI* pd, PDSystemEvent event, uint32_t arg);

static PDCallbackFunction* updateCb;
static void* updateUd;
static PDButtons held, prevHeld;

/* ---------- pixel ops ---------- */
static inline int color_at(LCDColor c, int x, int y)
{
	if (c == kColorBlack) return 0;
	if (c == kColorWhite) return 1;
	if (c == kColorClear) return -1;
	if (c == kColorXOR) return 2;
	const uint8_t* p = (const uint8_t*)c;
	if (!((p[8 + (y & 7)] >> (7 - (x & 7))) & 1)) return -1;
	return (p[y & 7] >> (7 - (x & 7))) & 1;
}

static inline void plot(int x, int y, LCDColor c)
{
	if (x < 0 || y < 0 || x >= W || y >= H) return;
	int v = color_at(c, x, y);
	if (v < 0) return;
	if (v == 2) fb[y][x] ^= 1; else fb[y][x] = (uint8_t)v;
}

static void g_clear(LCDColor c)
{
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) plot(x, y, c);
}

static void g_fillRect(int x, int y, int w, int h, LCDColor c)
{
	for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) plot(i, j, c);
}

static void g_drawRect(int x, int y, int w, int h, LCDColor c)
{
	for (int i = x; i < x + w; i++) { plot(i, y, c); plot(i, y + h - 1, c); }
	for (int j = y; j < y + h; j++) { plot(x, j, c); plot(x + w - 1, j, c); }
}

static void g_drawLine(int x0, int y0, int x1, int y1, int width, LCDColor c)
{
	int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
	int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy, guard = 0;
	int r0 = -(width - 1) / 2, r1 = width / 2;
	for (;;) {
		for (int a = r0; a <= r1; a++) for (int b = r0; b <= r1; b++) plot(x0 + a, y0 + b, c);
		if ((x0 == x1 && y0 == y1) || ++guard > 20000) break;
		int e2 = 2 * err;
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}

static void g_fillPolygon(int n, int* pts, LCDColor c, LCDPolygonFillRule rule)
{
	int ymin = H, ymax = -1;
	for (int i = 0; i < n; i++) {
		if (pts[2 * i + 1] < ymin) ymin = pts[2 * i + 1];
		if (pts[2 * i + 1] > ymax) ymax = pts[2 * i + 1];
	}
	if (ymin < 0) ymin = 0;
	if (ymax > H - 1) ymax = H - 1;
	for (int y = ymin; y <= ymax; y++) {
		float yc = y + 0.5f;
		float xs[64]; int ws[64], m = 0;
		for (int i = 0; i < n && m < 64; i++) {
			float x0 = pts[2 * i], y0 = pts[2 * i + 1];
			float x1 = pts[2 * ((i + 1) % n)], y1 = pts[2 * ((i + 1) % n) + 1];
			if ((y0 <= yc && y1 > yc) || (y1 <= yc && y0 > yc)) {
				xs[m] = x0 + (yc - y0) * (x1 - x0) / (y1 - y0);
				ws[m] = y1 > y0 ? 1 : -1;
				m++;
			}
		}
		for (int a = 1; a < m; a++) { /* insertion sort */
			float x = xs[a]; int w = ws[a], b = a - 1;
			while (b >= 0 && xs[b] > x) { xs[b + 1] = xs[b]; ws[b + 1] = ws[b]; b--; }
			xs[b + 1] = x; ws[b + 1] = w;
		}
		int wind = 0;
		for (int a = 0; a + 1 < m; a++) {
			wind += ws[a];
			int inside = rule == kPolygonFillEvenOdd ? (a % 2 == 0) : wind != 0;
			if (!inside) continue;
			int xa = (int)(xs[a] + 0.5f), xb = (int)(xs[a + 1] + 0.5f);
			if (xa < 0) xa = 0;
			if (xb > W) xb = W;
			for (int x = xa; x < xb; x++) plot(x, y, c);
		}
	}
}

static void g_fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3, LCDColor c)
{
	int p[6] = { x1, y1, x2, y2, x3, y3 };
	g_fillPolygon(3, p, c, kPolygonFillNonZero);
}

static void g_fillEllipse(int x, int y, int w, int h, float a0, float a1, LCDColor c)
{
	(void)a0; (void)a1;
	float cx = x + w / 2.0f, cy = y + h / 2.0f, rx = w / 2.0f, ry = h / 2.0f;
	for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) {
		float dx = (i + 0.5f - cx) / rx, dy = (j + 0.5f - cy) / ry;
		if (dx * dx + dy * dy <= 1) plot(i, j, c);
	}
}

static void g_drawEllipse(int x, int y, int w, int h, int lw, float a0, float a1, LCDColor c)
{
	(void)a0; (void)a1;
	float cx = x + w / 2.0f, cy = y + h / 2.0f, rx = w / 2.0f, ry = h / 2.0f;
	for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) {
		float dx = (i + 0.5f - cx) / rx, dy = (j + 0.5f - cy) / ry;
		float d = dx * dx + dy * dy, inner = (1 - lw / rx) * (1 - lw / rx);
		if (d <= 1 && d >= inner) plot(i, j, c);
	}
}

/* fonts: a dummy handle; text is a grey bar so layout is visible */
static int dummyFont;
static LCDFont* g_loadFont(const char* path, const char** err) { (void)path; (void)err; return (LCDFont*)&dummyFont; }
static void g_setFont(LCDFont* f) { (void)f; }
static int g_drawText(const void* t, size_t len, PDStringEncoding e, int x, int y)
{
	(void)t; (void)e;
	for (size_t i = 0; i < len; i++) {
		if (((const char*)t)[i] == ' ') continue;
		g_fillRect(x + (int)i * 6, y + 2, 5, 8, kColorBlack);
	}
	return (int)len * 6;
}
static int g_getTextWidth(LCDFont* f, const void* t, size_t len, PDStringEncoding e, int tr) { (void)f; (void)t; (void)e; (void)tr; return (int)len * 6; }
static uint8_t g_getFontHeight(LCDFont* f) { (void)f; return 12; }

/* ---------- system ---------- */
static void s_error(const char* fmt, ...) { va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); fputc('\n', stderr); exit(3); }
static void s_log(const char* fmt, ...) { va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); fputc('\n', stderr); }
static void s_setUpdateCallback(PDCallbackFunction* f, void* ud) { updateCb = f; updateUd = ud; }
static void s_getButtonState(PDButtons* cur, PDButtons* pushed, PDButtons* released)
{
	if (cur) *cur = held;
	if (pushed) *pushed = held & ~prevHeld;
	if (released) *released = prevHeld & ~held;
}
static float s_getCrankChange(void) { return 0; }
static int s_isCrankDocked(void) { return 1; }
static int s_setCrankSoundsDisabled(int f) { (void)f; return 0; }
static int menuDummy[8];
static PDMenuItem* s_addMenuItem(const char* t, PDMenuItemCallbackFunction* cb, void* ud) { (void)t; (void)cb; (void)ud; return (PDMenuItem*)&menuDummy[0]; }
static PDMenuItem* s_addCheckmarkMenuItem(const char* t, int v, PDMenuItemCallbackFunction* cb, void* ud) { (void)t; (void)v; (void)cb; (void)ud; return (PDMenuItem*)&menuDummy[1]; }
static PDMenuItem* s_addOptionsMenuItem(const char* t, const char** o, int n, PDMenuItemCallbackFunction* cb, void* ud) { (void)t; (void)o; (void)n; (void)cb; (void)ud; return (PDMenuItem*)&menuDummy[2]; }
static int s_getMenuItemValue(PDMenuItem* m) { (void)m; return 0; }
static void s_setMenuItemValue(PDMenuItem* m, int v) { (void)m; (void)v; }
static void s_drawFPS(int x, int y) { (void)x; (void)y; }
static void d_setRefreshRate(float r) { (void)r; }

/* ---------- sound (silent) ---------- */
static int synthDummy;
static PDSynth* sy_new(void) { return (PDSynth*)&synthDummy; }
static void sy_wave(PDSynth* s, SoundWaveform w) { (void)s; (void)w; }
static void sy_f(PDSynth* s, float v) { (void)s; (void)v; }
static int beeps;
static void sy_play(PDSynth* s, float f, float v, float l, uint32_t w) { (void)s; (void)f; (void)v; (void)l; (void)w; beeps++; }

/* ---------- PNG ---------- */
static void put32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE* f, const char* type, const uint8_t* data, uint32_t len)
{
	uint8_t hdr[8];
	put32(hdr, len);
	memcpy(hdr + 4, type, 4);
	fwrite(hdr, 1, 8, f);
	if (len) fwrite(data, 1, len, f);
	uLong crc = crc32(0, (const Bytef*)type, 4);
	if (len) crc = crc32(crc, data, len);
	uint8_t c[4];
	put32(c, (uint32_t)crc);
	fwrite(c, 1, 4, f);
}
static void save_png(const char* path, int scale)
{
	int w = W * scale, h = H * scale;
	size_t rawlen = (size_t)(w + 1) * h;
	uint8_t* raw = malloc(rawlen);
	for (int y = 0; y < h; y++) {
		raw[y * (w + 1)] = 0;
		for (int x = 0; x < w; x++) raw[y * (w + 1) + 1 + x] = fb[y / scale][x / scale] ? 0xB8 : 0x32;
	}
	uLongf zlen = compressBound(rawlen);
	uint8_t* z = malloc(zlen);
	compress2(z, &zlen, raw, rawlen, 9);
	FILE* f = fopen(path, "wb");
	if (!f) { perror(path); exit(2); }
	const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13];
	put32(ihdr, w); put32(ihdr + 4, h);
	ihdr[8] = 8; ihdr[9] = 0; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IDAT", z, (uint32_t)zlen);
	chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(raw); free(z);
}

static PDButtons parse_buttons(const char* s, const char** end)
{
	PDButtons b = 0;
	for (; *s; s++) {
		switch (*s) {
		case 'L': b |= kButtonLeft; break;
		case 'R': b |= kButtonRight; break;
		case 'U': b |= kButtonUp; break;
		case 'D': b |= kButtonDown; break;
		case 'A': b |= kButtonA; break;
		case 'B': b |= kButtonB; break;
		default: *end = s; return b;
		}
	}
	*end = s;
	return b;
}


/* ---------- launcher art: frame_dump --art <outdir> ---------- */
#include "../src/sim.h"
#include "../src/render.h"

static const char* glyph(char c)
{
	/* 5x7, rows top to bottom, '#' = ink */
	switch (c) {
	case 'F': return "######....#....####.#....#....#....";
	case 'L': return "#....#....#....#....#....#....#####";
	case 'I': return "#####..#....#....#....#....#..#####";
	case 'G': return ".###.#...##....#.####...##...#.###.";
	case 'H': return "#...##...##...#######...##...##...#";
	case 'T': return "#####..#....#....#....#....#....#..";
	case 'C': return ".###.#...##....#....#....#...#.###.";
	case 'U': return "#...##...##...##...##...##...#.###.";
	case 'B': return "####.#...##...#####.#...##...#####.";
	default: return 0;
	}
}

/* draws text with a white halo so it reads on any background */
static void big_text(const char* s, int x, int y, int px)
{
	for (int pass = 0; pass < 2; pass++) {
		int cx = x;
		for (const char* p = s; *p; p++) {
			const char* g = glyph(*p);
			if (g) {
				for (int r = 0; r < 7; r++)
					for (int c = 0; c < 5; c++)
						if (g[r * 5 + c] == '#') {
							if (pass == 0) g_fillRect(cx + c * px - 2, y + r * px - 2, px + 4, px + 4, kColorWhite);
							else g_fillRect(cx + c * px, y + r * px, px, px, kColorBlack);
						}
			}
			cx += 6 * px;
		}
	}
}

static void save_bw(const char* path, int x0, int y0, int w, int h)
{
	size_t rawlen = (size_t)(w + 1) * h;
	uint8_t* raw = malloc(rawlen);
	for (int y = 0; y < h; y++) {
		raw[y * (w + 1)] = 0;
		for (int x = 0; x < w; x++) raw[y * (w + 1) + 1 + x] = fb[y0 + y][x0 + x] ? 0xFF : 0x00;
	}
	uLongf zlen = compressBound(rawlen);
	uint8_t* z = malloc(zlen);
	compress2(z, &zlen, raw, rawlen, 9);
	FILE* f = fopen(path, "wb");
	if (!f) { perror(path); exit(2); }
	const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13];
	put32(ihdr, w); put32(ihdr + 4, h);
	ihdr[8] = 8; ihdr[9] = 0; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IDAT", z, (uint32_t)zlen);
	chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(raw); free(z);
	printf("saved %s (%dx%d)\n", path, w, h);
}

static int make_art(PlaydateAPI* api, const char* dir)
{
	static Sim s;
	Camera cam;
	char path[1024];
	render_init(api);
	sim_init(&s, 3, 3, 3);
	sim_launch_ais(&s);
	for (int i = 0; i < 30 * 40; i++) sim_step(&s, 1.0f / 30);
	/* a low view of the gaggle from beside and behind a sailplane */
	const Glider* g = &s.gliders[8];
	vec3 h = v3unit(v3(g->v.x, g->v.y, 0));
	memset(&cam, 0, sizeof(cam));
	camera_look(&cam, v3add(g->p, v3(-h.x * 1.6f - h.y * 0.5f, -h.y * 1.6f + h.x * 0.5f, 0.25f)),
	            v3add(g->p, v3(h.x * 2, h.y * 2, 0.35f)));
	render_world(api, &s, &cam, -1);
	big_text("FLIGHT CLUB", 200 - (11 * 6 * 5 - 5) / 2, 26, 5);
	snprintf(path, sizeof(path), "%s/launchImage.png", dir);
	save_bw(path, 0, 0, 400, 240);

	render_world(api, &s, &cam, -1);
	big_text("FLIGHT CLUB", 200 - (11 * 6 * 4 - 4) / 2, 20, 4);
	snprintf(path, sizeof(path), "%s/card.png", dir);
	save_bw(path, 25, 10, 350, 155);

	/* icon: a hang glider seen from below, by hand */
	static const char* icon[32] = {
		"................................",
		"................................",
		"................................",
		"................................",
		"...............##...............",
		"..............####..............",
		".............######.............",
		"............########............",
		"...........##########...........",
		"..........############..........",
		".........######..######.........",
		"........######....######........",
		".......######......######.......",
		"......######........######......",
		".....######..........######.....",
		"....######............######....",
		"...######......##......######...",
		"..######.......##.......######..",
		".######........##........######.",
		".#####.........##.........#####.",
		"...............##...............",
		"..............####..............",
		"..............#..#..............",
		".............#....#.............",
		"............########............",
		"...............##...............",
		"...............##...............",
		"................................",
		"................................",
		"................................",
		"................................",
		"................................",
	};
	g_clear(kColorWhite);
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++)
			if (icon[y][x] == '#') fb[y][x] = 0;
	snprintf(path, sizeof(path), "%s/icon.png", dir);
	save_bw(path, 0, 0, 32, 32);
	return 0;
}

static double lastMs;
extern int render_last_prims;
static int maxPrims; static long sumPrims, nPrims;
static void frame(PDButtons b)
{
	prevHeld = held;
	held = b;
	clock_t c0 = clock();
	updateCb(updateUd);
	lastMs = (clock() - c0) * 1000.0 / CLOCKS_PER_SEC;
	if (render_last_prims > maxPrims) maxPrims = render_last_prims;
	sumPrims += render_last_prims; nPrims++;
}

int main(int argc, char** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: frame_dump <outdir> <script>\n"); return 2; }
	static struct playdate_graphics gfx;
	static struct playdate_sys sys;
	static struct playdate_display disp;
	static struct playdate_sound snd;
	static struct playdate_sound_synth synth;
	static PlaydateAPI api;
	gfx.clear = g_clear; gfx.fillRect = g_fillRect; gfx.drawRect = g_drawRect; gfx.drawLine = g_drawLine;
	gfx.fillPolygon = g_fillPolygon; gfx.fillTriangle = g_fillTriangle; gfx.fillEllipse = g_fillEllipse;
	gfx.drawEllipse = g_drawEllipse; gfx.loadFont = g_loadFont; gfx.setFont = g_setFont; gfx.drawText = g_drawText;
	gfx.getTextWidth = g_getTextWidth; gfx.getFontHeight = g_getFontHeight;
	sys.error = s_error; sys.logToConsole = s_log; sys.setUpdateCallback = s_setUpdateCallback;
	sys.getButtonState = s_getButtonState; sys.getCrankChange = s_getCrankChange; sys.isCrankDocked = s_isCrankDocked;
	sys.setCrankSoundsDisabled = s_setCrankSoundsDisabled; sys.addMenuItem = s_addMenuItem;
	sys.addCheckmarkMenuItem = s_addCheckmarkMenuItem; sys.addOptionsMenuItem = s_addOptionsMenuItem;
	sys.getMenuItemValue = s_getMenuItemValue; sys.setMenuItemValue = s_setMenuItemValue; sys.drawFPS = s_drawFPS;
	disp.setRefreshRate = d_setRefreshRate;
	synth.newSynth = sy_new; synth.setWaveform = sy_wave; synth.setAttackTime = sy_f; synth.setReleaseTime = sy_f;
	synth.playNote = sy_play;
	snd.synth = &synth;
	api.graphics = &gfx; api.system = &sys; api.display = &disp; api.sound = &snd;

	if (strcmp(argv[1], "--art") == 0) return make_art(&api, argv[2]);
	eventHandler(&api, kEventInit, 0);
	eventHandler_called = 1;
	if (!updateCb) { fprintf(stderr, "no update callback\n"); return 3; }

	char path[1024];
	double worst = 0, total = 0;
	long frames = 0;
	const char* p = argv[2];
	while (*p) {
		while (*p == ' ' || *p == '\n' || *p == '\t') p++;
		if (!*p) break;
		if (*p == 'w') {
			int n = (int)strtol(p + 1, (char**)&p, 10);
			for (int i = 0; i < n; i++) { frame(0); total += lastMs; frames++; if (lastMs > worst) worst = lastMs; }
		} else if (*p == 'h') {
			const char* e;
			PDButtons b = parse_buttons(p + 1, &e);
			int n = (int)strtol(e, (char**)&p, 10);
			for (int i = 0; i < n; i++) { frame(b); total += lastMs; frames++; if (lastMs > worst) worst = lastMs; }
		} else if (*p == 's') {
			const char* e = p + 1;
			while (*e && *e != ' ' && *e != '\n') e++;
			snprintf(path, sizeof(path), "%s/%.*s.png", argv[1], (int)(e - p - 1), p + 1);
			save_png(path, 2);
			printf("saved %s\n", path);
			p = e;
		} else if (*p == 't') {
			printf("last frame %.2f ms\n", lastMs);
			p++;
		} else {
			const char* e;
			PDButtons b = parse_buttons(p, &e);
			if (e == p) { fprintf(stderr, "bad script at: %s\n", p); return 2; }
			frame(b); total += lastMs; frames++;
			p = e;
		}
	}
	printf("%ld frames, host time per frame: mean %.2f ms, worst %.2f ms, vario beeps %d\n",
	       frames, frames ? total / frames : 0, worst, beeps);
	printf("primitives per frame: mean %ld, max %d\n", nPrims ? sumPrims / nPrims : 0, maxPrims);
	return 0;
}
