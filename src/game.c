// Sunburn GP for the Tinker Pad. An 80s-style superbike race against the clock:
// five stages (desert, canyon, coast, night, alps), rivals to pass, corners to survive.
//
//   LEFT / RIGHT  steer            (on the title: choose EASY or NORMAL)
//   DOWN          brake            (the throttle is automatic, so one thumb is enough)
//   MID           start / carry on
//   SET           pause
//   RST           back to the title
//
// The game keeps the starter kit's three functions: game_init, game_update, game_draw.

#include "game.h"

#include <string.h>

#include "font5x7.h"
#include "sunburn_art.h"

#define RGB(r, g, b) RGB565(r, g, b)
#define HEX(h) RGB565(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255)

// ---------------------------------------------------------------- settings you can play with

#define START_TIME 52                                   // seconds on the clock at the start
static const int BONUS[5] = {0, 38, 36, 34, 32};        // seconds added at each check point
#define EASY_START 12                                   // extra seconds in EASY
#define EASY_BONUS 8
#define CARS_NORMAL 90                                  // rival riders on the whole course
#define CARS_EASY 50
#define TOP_KMH 284                                     // the number shown at full speed

// ---------------------------------------------------------------- track and physics constants

#define SEG 200.0f       // length of one road segment
#define ROAD 2000.0f     // half the road's width
#define CAM_H 1000.0f    // camera height above the road
#define DEPTH 0.8390996f // 1 / tan(50 degrees): the field of view
#define PLAYER_Z (CAM_H * DEPTH)
#define DRAW 170         // segments drawn ahead
#define STEP (1.0f / 60) // physics step; two of these per 30 Hz tick
#define MAXS 12000.0f    // top speed, world units a second
#define MAX_SEG 9000
#define STAGE_LEN 1450

enum { BG_DUNES, BG_MESAS, BG_SEA, BG_CITY, BG_PEAKS };
enum { S_TITLE, S_COUNT, S_RACE, S_OVER, S_GOAL };

typedef struct {
    const char *name;
    uint32_t sky_a, sky_b;
    uint16_t far1, far2, ground[2], road, rumble[2], lane;
    uint8_t props[4], nprops, bg;
    uint16_t sun;
} stage_t;

static const stage_t STAGES[5] = {
    {"DESERT", 0x13b4e0, 0xaef2ff, HEX(0xe6c47e), HEX(0xd4ab62), {HEX(0xf1dfa2), HEX(0xe7d18c)}, HEX(0x8e8e95),
     {HEX(0xd8332f), HEX(0xf4f4f4)}, HEX(0xececec), {SPR_CACTUS, SPR_CACTUS, SPR_DEADTREE, SPR_ROCK}, 4, BG_DUNES, HEX(0xfff4b8)},
    {"CANYON", 0xff6a3d, 0xffd29a, HEX(0x8f3a27), HEX(0xb8553a), {HEX(0xd0733f), HEX(0xc26737)}, HEX(0x7c6e6b),
     {HEX(0xf4f4f4), HEX(0x3b2a6c)}, HEX(0xf3e2cf), {SPR_BOULDER, SPR_ROCK, SPR_DEADTREE}, 3, BG_MESAS, HEX(0xffe6a6)},
    {"COAST", 0x2b8cf0, 0xc4e8ff, HEX(0x1f6fb8), HEX(0x3f8f5a), {HEX(0x78c350), HEX(0x6cb548)}, HEX(0x878b93),
     {HEX(0xf0f0f0), HEX(0x2a7de0)}, HEX(0xffffff), {SPR_PALM, SPR_PALM, SPR_BUSH}, 3, BG_SEA, 0},
    {"NIGHT", 0x05061a, 0x2d1756, HEX(0x161030), HEX(0xffd55a), {HEX(0x1e1e2a), HEX(0x252533)}, HEX(0x3c3c47),
     {HEX(0xff3fa4), HEX(0x2be0ff)}, HEX(0xffe066), {SPR_LAMP, SPR_LAMP, SPR_BUILDING}, 3, BG_CITY, 0},
    {"ALPS", 0x4fb2f5, 0xe4f5ff, HEX(0x6a87ab), HEX(0xffffff), {HEX(0xf4f7fc), HEX(0xe2e9f4)}, HEX(0x7d838d),
     {HEX(0xd8332f), HEX(0xf4f4f4)}, HEX(0xffffff), {SPR_PINE, SPR_PINE, SPR_PINE, SPR_ROCK}, 4, BG_PEAKS, 0},
};

// How wide each kind of sprite is in the world (the road is 4000 wide).
static int spr_world_w(int id) {
    switch (id) {
    case SPR_CACTUS: return 420;
    case SPR_DEADTREE: return 560;
    case SPR_ROCK: return 380;
    case SPR_BOULDER: return 700;
    case SPR_PALM: return 820;
    case SPR_BUSH: return 420;
    case SPR_LAMP: return 260;
    case SPR_BUILDING: return 1700;
    case SPR_PINE: return 640;
    case SPR_CHEVR: case SPR_CHEVL: return 330;
    case SPR_GSTART: case SPR_GCHECK: case SPR_GGOAL: return 5400;
    default: return 280; // bikes
    }
}

// ---------------------------------------------------------------- small maths helpers

static float fclamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float fabs_(float v) { return v < 0 ? -v : v; }
static int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int iround(float v) { return (int)(v < 0 ? v - 0.5f : v + 0.5f); }

// Sine, good to about 0.001, without needing the maths library.
static float fsin(float x) {
    int k = (int)(x * 0.15915494f);
    x -= (float)k * 6.2831853f;
    if (x > 3.1415927f) x -= 6.2831853f;
    if (x < -3.1415927f) x += 6.2831853f;
    float y = 1.27323954f * x - 0.405284735f * x * fabs_(x);
    return 0.225f * (y * fabs_(y) - y) + y;
}

// Repeatable random numbers, so the track is the same every time.
static uint32_t mul_state;
static uint32_t mul_next(uint32_t *a) {
    *a += 0x6D2B79F5u;
    uint32_t t = (*a ^ (*a >> 15)) * (1 | *a);
    t = (t + (t ^ (t >> 7)) * (61 | t)) ^ t;
    return t ^ (t >> 14);
}
static float frand(void) { return (float)(mul_next(&mul_state) >> 8) * (1.0f / 16777216.0f); }

static uint32_t fx_state = 12345; // for sparks and shakes
static float fxrand(void) { return (float)(mul_next(&fx_state) >> 8) * (1.0f / 16777216.0f); }

static uint32_t hash32(int n) {
    uint32_t h = ((uint32_t)n ^ 0x5bd1e995u) * 0x27d4eb2du;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    return h ^ (h >> 12);
}
static float hashf(int n) { return (float)(hash32(n) >> 8) * (1.0f / 16777216.0f); }

// ---------------------------------------------------------------- the track

#define CURVE_Q 16.0f  // curves are stored in sixteenths
#define HILL_Q 8.0f    // heights are stored in steps of eight world units
#define OFFS_Q 28.0f   // roadside positions

static int8_t seg_curve[MAX_SEG];
static int16_t seg_y[MAX_SEG + 1]; // height at the near edge of each segment
static uint8_t seg_spr[MAX_SEG];   // 0 = nothing, otherwise sprite id + 1
static int8_t seg_off[MAX_SEG];
static int nseg, stage_start[6];
static float max_pos;

static float world_y(int i) { return (float)seg_y[i] * HILL_Q; }

static void add_seg(float curve, float y) {
    if (nseg >= MAX_SEG) return;
    seg_curve[nseg] = (int8_t)iround(curve * CURVE_Q);
    seg_y[nseg + 1] = (int16_t)iround(y / HILL_Q);
    nseg++;
}

static float ease(float a, float b, float p) { return a + (b - a) * p * p * (3 - 2 * p); }

static void add_road(int e, int h, int l, float curve, int height) {
    float y0 = world_y(nseg), y1 = y0 + (float)height * SEG, t = (float)(e + h + l);
    for (int n = 0; n < e; n++) {
        float p = (float)n / (float)e;
        add_seg(curve * p * p, ease(y0, y1, (float)n / t));
    }
    for (int n = 0; n < h; n++) add_seg(curve, ease(y0, y1, (float)(e + n) / t));
    for (int n = 0; n < l; n++) add_seg(ease(curve, 0, (float)n / (float)l), ease(y0, y1, (float)(e + h + n) / t));
}

static void put_spr(int i, int id, float off) {
    seg_spr[i] = (uint8_t)(id + 1);
    seg_off[i] = (int8_t)iround(off * OFFS_Q);
}

static bool near_gate(int i, int dist) {
    if (i < 20) return true;
    for (int s = 0; s < 6; s++)
        if (i > stage_start[s] - dist && i < stage_start[s] + dist) return true;
    return false;
}

static int stage_of(int i) {
    int s = 4;
    while (s > 0 && i < stage_start[s]) s--;
    return s;
}

static void build_track(void) {
    static const float hills[5] = {.35f, .55f, .3f, .25f, .9f}, sharp[5] = {3.5f, 4.5f, 4, 5.5f, 4.5f};
    nseg = 0;
    seg_y[0] = 0;
    memset(seg_spr, 0, sizeof seg_spr);
    mul_state = 1986;
    for (int s = 0; s < 5; s++) {
        stage_start[s] = nseg;
        add_road(10, 40, 10, 0, 0);
        int target = nseg + STAGE_LEN;
        while (nseg < target) {
            int height = frand() < hills[s] ? iround(frand() * 50 - 25) : 0;
            // Steer the hills back towards zero, so heights always fit in seg_y.
            if (world_y(nseg) > 60000 && height > 0) height = -height;
            if (world_y(nseg) < -60000 && height < 0) height = -height;
            if (frand() < .28f) {
                add_road(20, 30 + (int)(frand() * 50), 20, 0, height);
            } else {
                int e = 25 + (int)(frand() * 20), h = 30 + (int)(frand() * 60), l = 25 + (int)(frand() * 20);
                float dir = frand() < .5f ? -1.0f : 1.0f;
                add_road(e, h, l, dir * (1.5f + frand() * sharp[s]), height);
            }
        }
    }
    stage_start[5] = nseg;
    add_road(10, 320, 10, 0, 0);
    max_pos = (float)(nseg - DRAW - 10) * SEG;

    mul_state = 42;
    for (int i = 0; i < nseg; i++) {
        if (near_gate(i, 14)) continue;
        const stage_t *st = &STAGES[stage_of(i)];
        float c = seg_curve[i] / CURVE_Q;
        if (fabs_(c) > 2.5f && i % 9 == 0) {
            put_spr(i, c > 0 ? SPR_CHEVR : SPR_CHEVL, c > 0 ? -1.18f : 1.18f);
        } else if (frand() < .24f) {
            int id = st->props[(int)(frand() * st->nprops)];
            float side = frand() < .5f ? -1.0f : 1.0f;
            put_spr(i, id, side * (id == SPR_BUILDING ? 2.3f + frand() * 1.5f : id == SPR_LAMP ? 1.2f : 1.3f + frand() * 1.9f));
        }
    }
    put_spr(9, SPR_GSTART, 0);
    for (int s = 1; s < 5; s++) put_spr(stage_start[s] + 1, SPR_GCHECK, 0);
    put_spr(stage_start[5] + 1, SPR_GGOAL, 0);
}

static int seg_at(float z) { return iclamp((int)(z / SEG), 0, nseg - 1); }

// Chequered line on the road: four segments at the start and at each gate.
static bool is_check(int i) {
    if (i >= 8 && i < 12) return true;
    for (int s = 1; s < 6; s++)
        if (i >= stage_start[s] && i < stage_start[s] + 4) return true;
    return false;
}

// ---------------------------------------------------------------- game state

typedef struct { float z, off, speed, phase; uint8_t img; } car_t;
static car_t cars[CARS_NORMAL];
static int ncars;

#define MAX_PART 26
typedef struct { float x, y, vx, vy, life; uint16_t col; } part_t;
static part_t parts[MAX_PART];

static int state, stage, easy, goal_bonus, top_score = 500000;
static bool built, paused;
static float position, player_x, speed, lean, time_left, score, gt, state_t, count, crash_t, shake, bg_off, msg_t;
static char msg[24];

static void add_part(float x, float y, float vx, float vy, float life, uint16_t col) {
    for (int i = 0; i < MAX_PART; i++)
        if (parts[i].life <= 0) {
            parts[i] = (part_t){x, y, vx, vy, life, col};
            return;
        }
}

static void place_cars(void) {
    ncars = easy ? CARS_EASY : CARS_NORMAL;
    for (int i = 0; i < ncars; i++) {
        cars[i].z = (40 + fxrand() * (float)(stage_start[5] - 60)) * SEG;
        cars[i].off = fxrand() * 1.5f - .75f;
        cars[i].speed = MAXS * (.34f + fxrand() * .36f);
        cars[i].phase = fxrand() * 6;
        cars[i].img = (uint8_t)(SPR_RIVAL0 + i % 5);
    }
}

static void reset_race(void) {
    position = player_x = speed = lean = score = crash_t = shake = msg_t = bg_off = 0;
    time_left = (float)(START_TIME + (easy ? EASY_START : 0));
    stage = 0;
    for (int i = 0; i < MAX_PART; i++) parts[i].life = 0;
    place_cars();
}

static void go(int s) { state = s; state_t = 0; }

void game_init(void) {
    if (!built) { build_track(); built = true; }
    paused = false;
    reset_race();
    go(S_TITLE);
}

static char *put_num(char *p, int n) {
    char b[12];
    int i = 0;
    do { b[i++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (i) *p++ = b[--i];
    *p = 0;
    return p;
}

static void save_top(void) { if ((int)score > top_score) top_score = (int)score; }

static void crash(void) {
    crash_t = 1.5f;
    speed = 0;
    shake = 1;
    for (int i = 0; i < 22; i++)
        add_part(GAME_W / 2 + fxrand() * 44 - 22, GAME_H - 28, fxrand() * 210 - 105, -fxrand() * 170 - 40, .6f + fxrand() * .6f,
                 fxrand() < .5f ? HEX(0xffd23a) : HEX(0xff6a2a));
}

static bool overlap(float x1, float w1, float x2, float w2) { return fabs_(x1 - x2) <= (w1 + w2) / 2; }

static void update_cars(float dt, int pidx) {
    for (int i = 0; i < ncars; i++) {
        car_t *c = &cars[i];
        if (c->z < max_pos) c->z += c->speed * dt;
        c->off += fsin(gt * .6f + c->phase) * .003f;
        int ahead = seg_at(c->z) - pidx;
        if (ahead > 0 && ahead < 10 && speed > c->speed && fabs_(player_x - c->off) < .3f) c->off += c->off > player_x ? .024f : -.024f;
        c->off = fclamp(c->off, -.85f, .85f);
    }
}

// One physics step (1/60 s).
static void step(float dt, uint8_t held) {
    int pidx = seg_at(position + PLAYER_Z);
    float pct = speed / MAXS, dx = dt * 2 * pct, curve = seg_curve[pidx] / CURVE_Q, steer = 0;

    position += speed * dt;
    if (position > max_pos) position = max_pos;

    if (crash_t > 0) {
        crash_t -= dt;
        if (crash_t <= 0) player_x = fclamp(player_x, -.6f, .6f); // back on the road
    } else if (state == S_RACE) {
        steer = held & JOY_LEFT ? -1.0f : held & JOY_RIGHT ? 1.0f : 0;
        player_x += steer * dx;
        speed += (held & JOY_DOWN ? -MAXS : MAXS / 5) * dt;
    } else if (state == S_GOAL) {
        speed += (MAXS * .45f - speed) * dt;
        player_x -= player_x * dt * 2;
    } else if (state == S_OVER) {
        speed -= MAXS / 5 * 1.5f * dt;
    }
    player_x -= dx * pct * curve * .3f; // corners push you outwards

    bool off = fabs_(player_x) > 1;
    if (off && speed > MAXS / 4) speed -= MAXS / 2 * dt;
    player_x = fclamp(player_x, -2.6f, 2.6f);
    speed = fclamp(speed, 0, MAXS);
    float grip = pct * 1.4f > 1 ? 1 : pct * 1.4f;
    lean += ((steer * .9f + curve * .06f) * grip - lean) * dt * 8;

    if (crash_t <= 0 && state == S_RACE) {
        if (off && seg_spr[pidx]) {
            int id = seg_spr[pidx] - 1;
            if (id < SPR_GSTART) {
                float fw = (float)spr_world_w(id) / ROAD, o = seg_off[pidx] / OFFS_Q;
                if (overlap(player_x, .16f, o + (o < 0 ? -fw : fw) / 2, fw * .5f)) crash();
            }
        }
        for (int i = 0; i < ncars && crash_t <= 0; i++) {
            car_t *c = &cars[i];
            if (seg_at(c->z) != pidx || speed <= c->speed || !overlap(player_x, .17f, c->off, .17f)) continue;
            speed = c->speed * (c->speed / speed) * .9f;
            position = c->z - PLAYER_Z - SEG * .3f;
            if (position < 0) position = 0;
            shake = .5f;
            break;
        }
        if (off && speed > MAXS / 4 * .6f && fxrand() < .5f)
            add_part(GAME_W / 2 + fxrand() * 24 - 12, GAME_H - 11, fxrand() * 90 - 45, -fxrand() * 55, .4f, STAGES[stage_of(pidx)].ground[1]);
    }
    bg_off += curve * pct * dt * 60 * 1.1f;
}

void game_update(uint8_t held, uint8_t pressed) {
    const float dt = 1.0f / GAME_TICK_HZ;
    if (pressed & JOY_RESET) { game_init(); return; }
    if ((pressed & JOY_SET) && (state == S_RACE || state == S_COUNT)) paused = !paused;
    if (paused) {
        if (pressed & JOY_MID) paused = false;
        return;
    }

    gt += dt;
    state_t += dt;
    if (msg_t > 0) msg_t -= dt;
    shake = shake > dt * 2 ? shake - dt * 2 : 0;
    for (int i = 0; i < MAX_PART; i++) {
        part_t *p = &parts[i];
        if (p->life <= 0) continue;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->vy += 350 * dt;
        p->life -= dt;
    }

    if (state == S_TITLE) {
        fx_state += held + 1; // so the rivals differ from game to game
        if (pressed & (JOY_LEFT | JOY_RIGHT)) easy = !easy;
        if (pressed & JOY_MID) { reset_race(); count = 3; go(S_COUNT); }
        return;
    }
    if (state == S_COUNT) {
        count -= dt;
        if (count <= 0) {
            go(S_RACE);
            strcpy(msg, "GO!");
            msg_t = 1;
        }
        return;
    }
    if ((state == S_OVER || state == S_GOAL) && state_t > 2 && (pressed & JOY_MID)) { game_init(); return; }

    update_cars(dt, seg_at(position + PLAYER_Z));
    step(STEP, held);
    step(STEP, held);

    if (state == S_RACE) {
        int idx = seg_at(position + PLAYER_Z);
        time_left -= dt;
        score += speed / MAXS * 2600 * dt;
        if (stage < 4 && idx >= stage_start[stage + 1]) {
            stage++;
            int b = BONUS[stage] + (easy ? EASY_BONUS : 0);
            time_left += (float)b;
            strcpy(msg, "CHECK POINT  +");
            put_num(msg + strlen(msg), b);
            msg_t = 2.2f;
        } else if (stage == 4 && idx >= stage_start[5]) {
            goal_bonus = (int)time_left * 10000;
            if (goal_bonus < 0) goal_bonus = 0;
            score += (float)goal_bonus;
            save_top();
            go(S_GOAL);
        } else if (time_left <= 0) {
            time_left = 0;
            save_top();
            go(S_OVER);
        }
    }
}

// ---------------------------------------------------------------- drawing into the current strip

static uint16_t *strip;
static int strip_y0, strip_y1;

static void span(uint16_t *row, int x0, int x1, uint16_t c) { // x0 .. x1-1
    if (x0 < 0) x0 = 0;
    if (x1 > GAME_W) x1 = GAME_W;
    for (; x0 < x1; x0++) row[x0] = c;
}

static void fill(int x, int y, int w, int h, uint16_t c) {
    int y1 = y + h;
    if (y < strip_y0) y = strip_y0;
    if (y1 > strip_y1) y1 = strip_y1;
    for (; y < y1; y++) span(strip + (y - strip_y0) * GAME_W, x, x + w, c);
}

static void text1(int x, int y, const char *s, uint16_t c, int k) {
    if (y >= strip_y1 || y + 7 * k <= strip_y0) return;
    for (; *s; s++, x += 6 * k) {
        const uint8_t *cols = font5x7_glyph(*s);
        for (int gx = 0; gx < 5; gx++)
            for (int gy = 0; gy < 7; gy++)
                if ((cols[gx] >> gy) & 1) fill(x + gx * k, y + gy * k, k, k, c);
    }
}

static void text(int x, int y, const char *s, uint16_t c, int k) { // with a drop shadow
    int d = k > 3 ? k / 2 : k > 1 ? 2 : 1;
    text1(x + d, y + d, s, 0, k);
    text1(x, y, s, c, k);
}

static int text_w(const char *s, int k) { return (int)strlen(s) * 6 * k - k; }
static void text_c(int cx, int y, const char *s, uint16_t c, int k) { text(cx - text_w(s, k) / 2, y, s, c, k); }
static void text_r(int rx, int y, const char *s, uint16_t c, int k) { text(rx - text_w(s, k), y, s, c, k); }

static void darken(int x0, int y0, int w, int h) { // see-through panel
    int y1 = y0 + h;
    if (y0 < strip_y0) y0 = strip_y0;
    if (y1 > strip_y1) y1 = strip_y1;
    for (int y = y0; y < y1; y++) {
        uint16_t *p = strip + (y - strip_y0) * GAME_W + x0;
        for (int i = 0; i < w; i++) p[i] = (uint16_t)((p[i] >> 2) & 0x39E7);
    }
}

// ---------------------------------------------------------------- one frame's worth of road, worked out once

typedef struct { int16_t x, w; uint8_t stage, kind; } row_t; // kind: 0/1 band, 2/3 chequers
typedef struct { int32_t x, y, w, h; int16_t clip; uint8_t img; } item_t;
#define MAX_ITEMS 90
#define COL_W 3
#define COLS (GAME_W / COL_W)

static row_t rows_[GAME_H];
static item_t items[MAX_ITEMS];
static int nitems, horizon, bg_stage, sun_x;
static uint8_t col_back[COLS], col_front[COLS], col_win[COLS];
static uint16_t sky[GAME_H];
static int sky_stage = -1;
static int bike_x, bike_y, bike_sin, bike_cos; // player's bike: pivot, and rotation in 1/4096ths

static void add_item(int id, float scale, float sx, float sy, float align, int clip) {
    if (nitems >= MAX_ITEMS) return;
    float w = (float)spr_world_w(id) * scale * (GAME_W / 2);
    if (w < 1.5f || w > 30000) return;
    float x = sx + w * align;
    if (x >= GAME_W || x + w <= 0) return;
    int h = iround(w * SPR[id].h / SPR[id].w);
    if (h < 1) h = 1;
    items[nitems++] = (item_t){iround(x), iround(sy) - h, iround(w), h, (int16_t)clip, (uint8_t)id};
}

static void background_columns(const stage_t *st) {
    int o = iround(bg_off / 2) * 2; // whole columns only, so the hills don't shimmer
    for (int i = 0; i < COLS; i++) {
        int u = i * 2 + o;
        float f = (float)u, back = 0, front = 0;
        col_win[i] = 0;
        if (st->bg == BG_DUNES) {
            back = 13 + 6 * fsin(f * .021f) + 4 * fsin(f * .053f + 1);
            front = 5 + 4 * fsin(f * .034f + 2);
        } else if (st->bg == BG_MESAS) {
            int k = u >= 0 ? u / 26 : (u - 25) / 26;
            back = hashf(k) < .55f ? 22 + hashf(k + 99) * 18 : 5 + hashf(k + 7) * 4;
            front = back * .45f;
        } else if (st->bg == BG_SEA) {
            int k = u >= 0 ? u / 40 : (u - 39) / 40;
            front = 8;
            back = hashf(k) < .25f ? 16 + 6 * fsin((float)(u - k * 40) / 40 * 3.14159f) : 0;
        } else if (st->bg == BG_CITY) {
            int k = u >= 0 ? u / 14 : (u - 13) / 14;
            back = 12 + hashf(k) * 42;
            if ((u & 2) && hashf(k * 31 + (u >> 2)) < .25f) col_win[i] = (uint8_t)(back * 1.33f * (.2f + .7f * hashf(k + u)));
        } else {
            back = 18 + 22 * fabs_(fsin(f * .011f)) + 12 * fabs_(fsin(f * .037f + 1));
            front = back < 24 ? back : 24;
        }
        col_back[i] = (uint8_t)iround(back * 1.33f);
        col_front[i] = (uint8_t)iround(front * 1.33f);
    }
}

static void prepare_frame(void) {
    static float px[DRAW + 1], py[DRAW + 1], ps[DRAW + 1]; // screen x, y and scale of each segment edge
    static int16_t clip[DRAW];
    int base = seg_at(position), pidx = seg_at(position + PLAYER_Z);
    float base_pct = position / SEG - (float)base, p_pct = (position + PLAYER_Z) / SEG - (float)pidx;
    float cam_y = world_y(pidx) + (world_y(pidx + 1) - world_y(pidx)) * p_pct + CAM_H;
    float x = 0, dx = -(seg_curve[base] / CURVE_Q * base_pct);
    int kick = shake > 0 ? iround((fxrand() - .5f) * 12 * shake) : 0;
    int maxy = GAME_H;

    bg_stage = stage_of(pidx);
    for (int y = 0; y < GAME_H; y++) rows_[y].w = -1;

    int n_draw = nseg - base < DRAW ? nseg - base : DRAW;
    for (int n = 0; n <= n_draw; n++) {
        float z = (float)(base + n) * SEG - position;
        if (z < 20) z = 20; // the edge behind the camera
        float s = DEPTH / z;
        ps[n] = s;
        px[n] = GAME_W / 2 + s * (x - player_x * ROAD) * (GAME_W / 2) + (float)kick;
        py[n] = GAME_H / 2 - s * (world_y(base + n) - cam_y) * (GAME_H / 2);
        if (n == n_draw) break;
        x += dx;
        dx += seg_curve[base + n] / CURVE_Q;
    }
    for (int n = 0; n < n_draw; n++) {
        clip[n] = (int16_t)maxy;
        float y1 = py[n], y2 = py[n + 1];
        int top = iround(y2);
        if (top >= maxy || y2 >= y1) continue;
        if (top < 0) top = 0;
        int seg = base + n;
        uint8_t kind = (uint8_t)(is_check(seg) ? 2 + (seg & 1) : (seg / 3) & 1), st = (uint8_t)stage_of(seg);
        float w1 = ps[n] * ROAD * (GAME_W / 2), w2 = ps[n + 1] * ROAD * (GAME_W / 2), k = 1 / (y1 - y2);
        for (int y = top; y < maxy; y++) {
            float t = fclamp(((float)y - y2) * k, 0, 1);
            rows_[y] = (row_t){(int16_t)iround(px[n + 1] + (px[n] - px[n + 1]) * t), (int16_t)iround(w2 + (w1 - w2) * t), st, kind};
        }
        maxy = top;
    }
    horizon = maxy;

    // Roadside sprites and rivals, nearest first; they are drawn in reverse.
    nitems = 0;
    static uint8_t car_at[DRAW]; // 1 + the first rival in each segment
    static uint8_t car_next[CARS_NORMAL];
    memset(car_at, 0, sizeof car_at);
    for (int i = 0; i < ncars; i++) {
        int n = seg_at(cars[i].z) - base;
        if (n < 1 || n >= n_draw) continue;
        car_next[i] = car_at[n];
        car_at[n] = (uint8_t)(i + 1);
    }
    for (int n = 1; n < n_draw; n++) {
        for (int i = car_at[n]; i; i = car_next[i - 1]) {
            const car_t *c = &cars[i - 1];
            float p = c->z / SEG - (float)(base + n), s = ps[n] + (ps[n + 1] - ps[n]) * p;
            add_item(c->img, s, px[n] + (px[n + 1] - px[n]) * p + s * c->off * ROAD * (GAME_W / 2), py[n] + (py[n + 1] - py[n]) * p, -.5f, clip[n]);
        }
        if (seg_spr[base + n]) {
            int id = seg_spr[base + n] - 1;
            float o = seg_off[base + n] / OFFS_Q;
            add_item(id, ps[n], px[n] + ps[n] * o * ROAD * (GAME_W / 2), py[n], id >= SPR_GSTART ? -.5f : o < 0 ? -1.0f : 0, clip[n]);
        }
    }

    // Backdrop. The sky is a fixed gradient so it only has to be sent to the screen once a stage.
    const stage_t *st = &STAGES[bg_stage];
    if (sky_stage != bg_stage) {
        sky_stage = bg_stage;
        for (int y = 0; y < GAME_H; y++) {
            int k = (y / 4 * 4) * 256 / 176, c[3];
            if (k > 256) k = 256;
            for (int i = 0; i < 3; i++) {
                int a = (int)(st->sky_a >> (16 - 8 * i)) & 255, b = (int)(st->sky_b >> (16 - 8 * i)) & 255;
                c[i] = a + (b - a) * k / 256;
            }
            sky[y] = RGB(c[0], c[1], c[2]);
        }
    }
    background_columns(st);
    sun_x = (300 - iround(bg_off * .15f)) % 560;
    if (sun_x < -40) sun_x += 560;

    // The player's bike.
    float a = lean * .42f, bx = 0, by = 0;
    if (crash_t > 0) {
        float k = 1.5f - crash_t;
        bx = (player_x < 0 ? -1.0f : 1.0f) * k * 60;
        by = -fsin((k > 1.1f ? 1 : k / 1.1f) * 3.14159f) * 36;
        a = k * 9;
    } else if (state == S_RACE && !paused) {
        by = fabs_(player_x) > 1 ? -fxrand() * 5 * speed / MAXS : fxrand() < .3f ? -speed / MAXS * 1.4f : 0;
    }
    bike_x = GAME_W / 2 + iround(bx) + kick;
    bike_y = GAME_H - 4 + iround(by);
    bike_sin = iround(fsin(a) * 4096);
    bike_cos = iround(fsin(a + 1.5707963f) * 4096);
}

static void draw_backdrop_row(uint16_t *row, int y) {
    const stage_t *st = &STAGES[bg_stage];
    span(row, 0, GAME_W, sky[y]);
    int d = horizon - y;
    if (st->bg == BG_CITY && d > 74) {
        for (int i = 0; i < 40; i++)
            if ((int)(hash32(i) % 150) == y) span(row, (int)(hash32(i + 60) % GAME_W), (int)(hash32(i + 60) % GAME_W) + 2, i & 1 ? 0xFFFF : HEX(0x8080a0));
    }
    if (st->sun) {
        int dy = y - 82, r = 20;
        if (dy > -r && dy < r) {
            int h = 0;
            while ((h + 1) * (h + 1) + dy * dy <= r * r) h++;
            span(row, sun_x - h, sun_x + h, st->sun);
        }
    }
    if (d > 76) return;
    // City and islands use "far1" behind; the others put "far2" behind.
    uint16_t back = st->bg == BG_CITY ? st->far1 : st->far2, front = st->far1;
    for (int i = 0; i < COLS; i++) {
        uint16_t c;
        if (d <= col_front[i]) c = front;
        else if (d <= col_back[i]) c = back;
        else continue;
        if (col_win[i] && d >= col_win[i] && d < col_win[i] + 2) c = st->far2;
        uint16_t *p = row + i * COL_W;
        p[0] = p[1] = p[2] = c;
    }
}

static void draw_road_row(uint16_t *row, int y) {
    const row_t *r = &rows_[y];
    const stage_t *st = &STAGES[r->stage];
    int k = r->kind & 1, x = r->x, w = r->w, rum = w / 7;
    if (r->kind >= 2) {
        span(row, 0, GAME_W, st->ground[k]);
        for (int i = 0; i < 8; i++) span(row, x - w + w * i / 4, x - w + w * (i + 1) / 4, (i + k) & 1 ? HEX(0xf4f4f4) : HEX(0x1a1a1a));
        return;
    }
    span(row, 0, x - w - rum, st->ground[k]);
    span(row, x + w + rum, GAME_W, st->ground[k]);
    span(row, x - w - rum, x - w, st->rumble[k]);
    span(row, x + w, x + w + rum, st->rumble[k]);
    // One flat tarmac colour: the screen link is slow, and only pixels that change are sent.
    // The kerbs, lane marks and ground bands are what give the feeling of speed.
    span(row, x - w, x + w, st->road);
    if (!k) {
        int l = w / 30, a = w / 3;
        if (l < 1) l = 1;
        span(row, x - a - l / 2, x - a - l / 2 + l, st->lane);
        span(row, x + a - l / 2, x + a - l / 2 + l, st->lane);
    }
}

static void draw_item(const item_t *it) {
    int y0 = it->y > strip_y0 ? it->y : strip_y0, y1 = it->y + it->h;
    if (y1 > it->clip) y1 = it->clip;
    if (y1 > strip_y1) y1 = strip_y1;
    if (y0 >= y1) return;
    const spr_t *s = &SPR[it->img];
    int x0 = it->x > 0 ? it->x : 0, x1 = it->x + it->w < GAME_W ? it->x + it->w : GAME_W;
    uint32_t du = ((uint32_t)s->w << 16) / (uint32_t)it->w;
    for (int y = y0; y < y1; y++) {
        const uint8_t *src = s->px + (y - it->y) * s->h / it->h * s->w;
        uint16_t *dst = strip + (y - strip_y0) * GAME_W;
        uint32_t u = (uint32_t)(x0 - it->x) * du;
        for (int x = x0; x < x1; x++, u += du) {
            uint8_t v = src[u >> 16];
            if (v) dst[x] = ART_PAL[v];
        }
    }
}

// The player's bike, 66 x 88 pixels, turned about the point where the tyre meets the road.
#define BIKE_W 66
#define BIKE_H 88
static void draw_bike(void) {
    int cy = crash_t > 0 ? bike_y - 30 : bike_y, pivot = crash_t > 0 ? BIKE_H / 2 : BIKE_H;
    int y0 = cy - 95 > strip_y0 ? cy - 95 : strip_y0, y1 = cy + 60 < strip_y1 ? cy + 60 : strip_y1;
    const spr_t *s = &SPR[SPR_PLAYER];
    const int su = (s->w << 12) / BIKE_W, sv = (s->h << 12) / BIKE_H;
    int x0 = iclamp(bike_x - 95, 0, GAME_W), x1 = iclamp(bike_x + 95, 0, GAME_W);
    for (int y = y0; y < y1; y++) {
        uint16_t *dst = strip + (y - strip_y0) * GAME_W;
        int dy = y - cy, dx = x0 - bike_x;
        int u = dx * bike_cos + dy * bike_sin + ((BIKE_W / 2) << 12), v = -dx * bike_sin + dy * bike_cos + (pivot << 12);
        for (int x = x0; x < x1; x++, u += bike_cos, v -= bike_sin) {
            if (u < 0 || v < 0 || u >= BIKE_W << 12 || v >= BIKE_H << 12) continue;
            uint8_t c = s->px[(((v >> 12) * sv) >> 12) * s->w + (((u >> 12) * su) >> 12)];
            if (c) dst[x] = ART_PAL[c];
        }
    }
}

// ---------------------------------------------------------------- scores and messages

#define GOLD HEX(0xffd23a)
#define RED HEX(0xff5544)
#define GREEN HEX(0x5be283)
#define WHITE 0xFFFF

static void label(int x, int y, const char *s, uint16_t c) {
    int w = text_w(s, 2) + 9;
    fill(x, y, w, 20, WHITE);
    fill(x + 1, y + 1, w - 2, 18, HEX(0x1c3038));
    text(x + 5, y + 3, s, c, 2);
}

static void draw_hud(void) {
    char b[16];
    if (strip_y0 >= 88) return;
    int shown = (int)score / 10 * 10;
    label(6, 6, "TOP", RED);
    put_num(b, top_score > shown ? top_score : shown);
    text(56, 9, b, RED, 2);
    label(206, 6, "TIME", GOLD);
    label(298, 6, "SCORE", GREEN);
    put_num(b, shown);
    text_r(472, 9, b, GREEN, 2);
    if (state == S_TITLE) return;
    text(6, 32, "COURSE", WHITE, 2);
    text(84, 32, STAGES[stage].name, GREEN, 2);
    strcpy(b, "STAGE ");
    put_num(b + 6, stage + 1);
    text(6, 50, b, WHITE, 2);

    int t = (int)(time_left + .999f);
    bool warn = t <= 10 && state == S_RACE;
    if (!warn || ((int)(gt * 4) & 1)) {
        put_num(b, t);
        text_c(235, 31, b, warn ? RED : GOLD, 4);
    }
    text(300, 32, "SPEED", GOLD, 2);
    char *e = put_num(b, iround(speed / MAXS * TOP_KMH));
    strcpy(e, "KM");
    text_r(472, 32, b, WHITE, 2);

    int s0 = stage_start[stage], s1 = stage_start[stage + 1];
    int f = iclamp((seg_at(position + PLAYER_Z) - s0) * 126 / (s1 - s0), 0, 126);
    text(6, 68, "S", GOLD, 2);
    text(152, 68, "G", GOLD, 2);
    for (int i = 0; i < 7; i++) fill(22 + i * 18, 74, 14, 3, WHITE);
    fill(22, 73, f, 5, HEX(0xff9a1f));
}

static void panel(int y, int h) {
    darken(56, y, 368, h);
    fill(56, y, 368, 2, GOLD);
    fill(56, y + h - 2, 368, 2, GOLD);
}

static void draw_title(void) {
    static const uint16_t LOGO[7] = {HEX(0xfff7c9), HEX(0xffe58a), HEX(0xffd04a), HEX(0xff8a1f), HEX(0xf0502b), HEX(0xe8342b), HEX(0x9d1a12)};
    const char *name = "SUNBURN GP";
    int k = 7, w = text_w(name, k), y = 84;
    panel(72, 204);
    if (y < strip_y1 && y + 60 > strip_y0) {
        for (int pass = 0; pass < 2; pass++) {
            int x = GAME_W / 2 - w / 2 * 5 / 6;
            for (const char *s = name; *s; s++, x += 5 * k) {
                const uint8_t *cols = font5x7_glyph(*s);
                for (int gy = 0; gy < 7; gy++)
                    for (int gx = 0; gx < 5; gx++)
                        if ((cols[gx] >> gy) & 1) fill(x + gx * 6 + (6 - gy) + (pass ? 0 : 3), y + gy * k + (pass ? 0 : 3), 6, k, pass ? LOGO[gy] : 0);
            }
        }
    }
    text_c(240, 144, "5 STAGES. BEAT THE CLOCK.", WHITE, 2);
    text_c(240, 168, "LEFT RIGHT STEER   DOWN BRAKE", HEX(0x9fe8ff), 2);
    text_c(240, 204, easy ? "<  EASY  >" : "<  NORMAL  >", easy ? GREEN : GOLD, 3);
    if (((int)(gt * 2.5f) & 1) == 0) text_c(240, 246, "PRESS MID TO START", RED, 2);
}

static void draw_messages(void) {
    char b[24];
    bool blink = ((int)(gt * 2.5f) & 1) == 0;
    if (state == S_TITLE) { draw_title(); return; }
    if (state == S_COUNT) {
        put_num(b, iclamp((int)(count + .999f), 1, 3));
        text_c(240, 120, b, GOLD, 7);
    } else if (state == S_OVER) {
        panel(104, 120);
        text_c(240, 118, "TIME UP", RED, 4);
        text_c(240, 160, "GAME OVER", WHITE, 3);
        if (state_t > 2 && blink) text_c(240, 198, "PRESS MID", GOLD, 2);
    } else if (state == S_GOAL) {
        panel(92, 142);
        text_c(240, 104, "GOAL!", GREEN, 5);
        strcpy(b, "TIME BONUS ");
        put_num(b + 11, goal_bonus);
        text_c(240, 152, b, WHITE, 2);
        strcpy(b, "SCORE ");
        put_num(b + 6, (int)score);
        text_c(240, 176, b, GOLD, 2);
        if (state_t > 2 && blink) text_c(240, 208, "PRESS MID", RED, 2);
    } else if (msg_t > 0 && ((int)(gt * 6) & 1)) {
        text_c(240, 112, msg, WHITE, 3);
    }
    if (paused) {
        panel(120, 84);
        text_c(240, 134, "PAUSED", GOLD, 4);
        text_c(240, 176, "SET TO CARRY ON", WHITE, 2);
    }
}

void game_draw(uint16_t *buf, int y0, int rows) {
    if (y0 == 0) prepare_frame();
    strip = buf;
    strip_y0 = y0;
    strip_y1 = y0 + rows;

    for (int y = y0; y < strip_y1; y++) {
        uint16_t *row = buf + (y - y0) * GAME_W;
        if (rows_[y].w >= 0) draw_road_row(row, y);
        else draw_backdrop_row(row, y);
    }
    for (int i = nitems - 1; i >= 0; i--) draw_item(&items[i]);
    if (state != S_TITLE) draw_bike();
    for (int i = 0; i < MAX_PART; i++)
        if (parts[i].life > 0) fill((int)parts[i].x, (int)parts[i].y, 4, 4, parts[i].col);
    draw_hud();
    draw_messages();
}
