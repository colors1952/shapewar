/* anim.c - see anim.h. */
#include "anim.h"
#include "rlgl.h"
#include <math.h>

/* ---- curves -------------------------------------------------------------- */
static float clamp01(float x) { return fmaxf(0, fminf(1, x)); }
static float ease_out(float x) { x = 1 - clamp01(x); return 1 - x * x * x; }
static float smooth(float x) { x = clamp01(x); return x * x * (3 - 2 * x); }
/* 0 -> 1 in `up` seconds, then back to 0 in `down` */
static float bump(float t, float up, float down) { return t < up ? ease_out(t / up) : 1 - smooth((t - up) / down); }
static float spring(float t, float hz, float decay) { return expf(-t * decay) * cosf(2 * PI * hz * t); }
/* 0 until `lead` seconds before the attack, 1 at it */
static float windup(Attack a, float lead) { return smooth(1 - a.until / lead); }
/* fixed noise in -1..1 */
static float noise(int i) { float x = sinf(i * 127.1f + 3.7f) * 43758.5f; return 2 * (x - floorf(x)) - 1; }

/* ---- bodies -------------------------------------------------------------- */
Pose pose_add(Pose a, Pose b)
{
    return (Pose){ a.fwd + b.fwd, a.side + b.side, a.lift + b.lift, a.len * b.len, a.wid * b.wid, a.turn + b.turn };
}

static void draw_shadow(Vector2 c, float r, float alpha) { DrawEllipse((int)c.x, (int)c.y, r, r * 0.65f, Fade(BLACK, alpha)); }

void draw_posed(UnitType type, Goal goal, Color col, float angle, Vector2 at, Pose p)
{
    float radius = px_of(UNIT_DEFS[type].radius);
    if (p.lift > 0) draw_shadow((Vector2){ at.x, at.y + radius * 0.5f }, radius * 0.9f, 0.28f);
    rlPushMatrix();
    rlTranslatef(at.x, at.y - p.lift, 0);
    rlRotatef(angle, 0, 0, 1);
    rlTranslatef(p.fwd, p.side, 0);
    rlRotatef(p.turn, 0, 0, 1);
    rlScalef(p.len, p.wid, 1);
    draw_shape(type, goal, col, 0, 0, 0);
    rlPopMatrix();
}

/* leans back, then flattens against its foe */
static Pose smack(Attack a)
{
    float w = windup(a, 0.18f), k = bump(a.since, 0.05f, 0.22f), flat = bump(fmaxf(0, a.since - 0.02f), 0.04f, 0.2f);
    return (Pose){ .fwd = -4 * w + 9 * k, .len = 1 + 0.12f * w - 0.4f * flat, .wid = 1 - 0.08f * w + 0.3f * flat };
}
/* stretches while it aims, snaps back when it shoots */
static Pose bow(Attack a)
{
    float w = windup(a, 0.38f), s = spring(a.since, 6, 13);
    return (Pose){ .fwd = -3 * w + 2 * s, .len = 1 + 0.5f * w - 0.35f * s, .wid = 1 - 0.3f * w + 0.3f * s };
}
static Pose shove(Attack a)
{
    float w = windup(a, 0.28f), k = bump(a.since, 0.07f, 0.35f);
    return (Pose){ .fwd = -5 * w + 14 * k, .len = 1 - 0.15f * w + 0.15f * k, .wid = 1 + 0.1f * w - 0.08f * k };
}
static Pose pierce(Attack a)
{
    float w = windup(a, 0.2f), k = bump(a.since, 0.06f, 0.26f);
    return (Pose){ .fwd = -6 * w + 11 * k, .len = 1 - 0.18f * w + 0.4f * k, .wid = 1 + 0.12f * w - 0.25f * k };
}
/* squeezes itself flat while it loads, then springs forward */
static Pose heave(Attack a)
{
    float w = windup(a, 1.0f), s = spring(a.since, 3.5f, 7);
    return (Pose){ .fwd = -5 * w + 5 * s, .len = 1 - 0.28f * w + 0.28f * s, .wid = 1 + 0.14f * w - 0.14f * s };
}

static const struct { Pose (*pose)(Attack); int afterimages; } ATTACKS[] = {
    [U_CIRCLE]   = { smack,  0 },
    [U_TRIANGLE] = { bow,    0 },
    [U_SQUARE]   = { shove,  0 },
    [U_DART]     = { pierce, 4 },
    [U_CATAPULT] = { heave,  0 },
};
_Static_assert(sizeof ATTACKS / sizeof ATTACKS[0] == U_TYPES, "every unit type needs an ATTACKS entry");

Pose attack_pose(UnitType type, Attack a) { return ATTACKS[type].pose(a); }

void draw_afterimages(UnitType type, Goal goal, Color col, float angle, Vector2 at, Attack a)
{
    const float APART_S = 0.022f, GONE_S = 0.35f;
    if (a.since > GONE_S) return;
    for (int i = ATTACKS[type].afterimages; i > 0; i--) {
        Attack then = { a.since - i * APART_S, a.until + i * APART_S };
        if (then.since < 0) continue;
        Pose p = attack_pose(type, then);
        p.fwd -= 3.2f * i * bump(a.since, 0.05f, GONE_S - 0.05f);
        draw_posed(type, goal, Fade(col, 0.45f - 0.08f * i), angle, at, p);
    }
}

Pose flinch(float t) { return (Pose){ .fwd = -6 * bump(t, 0.04f, 0.22f), .len = 1, .wid = 1 }; }

Pose waddle(float walked, float gait)
{
    const float STEP = 18;                 /* pixels */
    float s = gait * sinf(PI * walked / STEP);
    return (Pose){ .side = 1.8f * s, .turn = 11 * s, .len = 1, .wid = 1 };
}

Pose drop_in(float t)
{
    const float FALL_S = 0.22f;
    if (t < FALL_S) return (Pose){ .lift = 46 * (1 - t * t / (FALL_S * FALL_S)), .len = 1, .wid = 1 };
    float squash = 1 + 0.3f * spring(t - FALL_S, 3, 10);
    return (Pose){ .len = squash, .wid = squash };
}

Pose cheer(float t)
{
    const float EVERY_S = 1.0f;
    t = fmodf(t, EVERY_S);
    float size = 1 + 0.25f * bump(t, 0.2f, 0.4f);
    return (Pose){ .len = size, .wid = size, .turn = 360 * smooth(t / 0.6f) };
}

/* ---- shots --------------------------------------------------------------- */
static Vector2 between(Vector2 a, Vector2 b, float p) { return (Vector2){ a.x + (b.x - a.x) * p, a.y + (b.y - a.y) * p }; }

void draw_streak(Vector2 from, Vector2 tip)
{
    enum { PARTS = 6 };
    const float PART = 3.5f;               /* pixels */
    float flown = hypotf(tip.x - from.x, tip.y - from.y);
    for (int i = PARTS - 1; i >= 0; i--) {
        if (flown <= i * PART) continue;
        DrawLineEx(between(tip, from, fminf(1, (i + 1) * PART / flown)), between(tip, from, i * PART / flown),
                   3.4f - i * 0.45f, Fade(YELLOW, 1 - i * 0.16f));
    }
}

void draw_boulder(Vector2 from, Vector2 to, float p)
{
    Vector2 ground = between(from, to, p);
    float height = 4 * p * (1 - p);
    draw_shadow(ground, 7 - 2.5f * height, 0.43f - 0.2f * height);
    DrawCircleV((Vector2){ ground.x, ground.y - 44 * height }, 6 + 2.5f * height, YELLOW);
}

void draw_landing(Vector2 c, float splash, float t)
{
    t /= 0.4f;
    if (t >= 1) return;
    float r = (splash + 10) * ease_out(t);
    DrawCircleV(c, r * 0.8f, Fade(WHITE, 0.5f * (1 - t) * (1 - t)));
    DrawRing(c, r - 4 * (1 - t) - 0.5f, r, 0, 360, 40, Fade(WHITE, 1 - t));
}

/* An uneven hole with a few bent cracks around it. */
void draw_crater(Vector2 c, float splash, int seed, float t)
{
    enum { EDGE = 14 };
    const float FLAT = 0.85f;
    float left = 1 - smooth((t - 0.5f) / 0.9f), size = splash * (1.2f + 0.2f * noise(seed));
    if (left <= 0) return;
    Color col = Fade((Color){ 28, 40, 28, 255 }, 0.75f * left);

    Vector2 hole[EDGE + 2] = { c };
    for (int i = 0; i <= EDGE; i++) {      /* counter-clockwise on screen, as raylib needs */
        float dir = -2 * PI * i / EDGE, r = size * (1 + 0.18f * noise(seed + 1 + i % EDGE));
        hole[i + 1] = (Vector2){ c.x + cosf(dir) * r, c.y + sinf(dir) * r * FLAT };
    }
    DrawTriangleFan(hole, EDGE + 2, col);

    int cracks = 6 + (int)(2.99f * noise(seed + 20));
    for (int i = 0; i < cracks; i++) {
        const int n = seed + 30 + 3 * i;
        float dir = (i + 0.35f * noise(n)) * 2 * PI / cracks + seed, bend = dir + 0.5f * noise(n + 1);
        float mid = size * 1.3f, len = size * (0.35f + 0.25f * noise(n + 2));
        Vector2 in = { c.x + cosf(dir) * size * 0.8f, c.y + sinf(dir) * size * 0.8f * FLAT };
        Vector2 knee = { c.x + cosf(dir) * mid, c.y + sinf(dir) * mid * FLAT };
        DrawLineEx(in, knee, 2.2f, col);
        DrawLineEx(knee, (Vector2){ knee.x + cosf(bend) * len, knee.y + sinf(bend) * len * FLAT }, 1.4f, col);
    }
}

Vector2 landing_shake(float t)
{
    const float SHAKE_S = 0.3f;
    int jolt = (int)(t * 50);
    float far = 3.5f * (1 - clamp01(t / SHAKE_S));
    return (Vector2){ far * noise(jolt), far * noise(jolt + 99) };
}

/* ---- hits ---------------------------------------------------------------- */
void draw_sparks(Vector2 c, float angle, float t)
{
    enum { SPARKS = 6 };
    t /= 0.24f;
    if (t >= 1) return;
    float near = 9 + 15 * ease_out(t), far = near + 7 * (1 - t);
    for (int i = 0; i < SPARKS; i++) {
        float dir = angle * DEG2RAD + 1.4f * (2.0f * i / (SPARKS - 1) - 1) + 0.2f * noise(i);
        DrawLineEx((Vector2){ c.x + cosf(dir) * near, c.y + sinf(dir) * near },
                   (Vector2){ c.x + cosf(dir) * far, c.y + sinf(dir) * far }, 2, Fade((Color){ 255, 226, 130, 255 }, 1 - t * t));
    }
}

/* 3x5 big pixels a digit: 3 bits a row, from the top */
static void draw_digits(const char *digits, Vector2 at, Color col)
{
    enum { COLS = 3, CELLS = 15 };
    static const int INK[10] = { 075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717 };
    for (; *digits; digits++, at.x += (COLS + 1) * BIG_PX)
        for (int i = 0; i < CELLS; i++)
            if (INK[*digits - '0'] >> (CELLS - 1 - i) & 1)
                DrawRectangleV((Vector2){ at.x + i % COLS * BIG_PX, at.y + i / COLS * BIG_PX }, (Vector2){ BIG_PX, BIG_PX }, col);
}

void draw_damage(Vector2 c, int dmg, int seed, float t)
{
    t /= 0.6f;
    if (t >= 1) return;
    const char *txt = TextFormat("%d", dmg);
    Vector2 at = { c.x + 7 * noise(seed) - 2 * BIG_PX * (float)TextLength(txt), c.y - 22 - 12 * ease_out(t) };
    draw_digits(txt, (Vector2){ at.x + BIG_PX, at.y + BIG_PX }, Fade(BLACK, 1 - t * t));
    draw_digits(txt, at, Fade((Color){ 255, 240, 170, 255 }, 1 - t * t));
}
