/* fight.c - the fight screen: runs the sim, and draws it with some life of its own. */
#include "game.h"
#include "anim.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>

#define MAX_SPEED_SHIFT (FIGHT_SPEED_COUNT - 1)   /* fight speed = 1 << shift */
#define TURN_PER_TICK 20.0f       /* degrees a unit is drawn turning per sim tick, at most */
#define GAIT_PER_TICK 0.3f        /* how fast a unit starts and stops waddling */
#define HURT_FADE_S   0.25f       /* seconds a hurt unit takes to fade from white back to its colour */
#define BAR_DRAIN     6.0f        /* how fast the pale part of a health bar goes, per second */
#define SWELL_S       0.10f       /* seconds a dying unit swells before it pops... */
#define PIECES_S      0.30f       /* ...and its pieces fly */
#define DROP_WAVE_S   0.35f       /* the front lines drop in first, the back edges this much later */
#define OPENING_S     (DROP_WAVE_S + DROP_S)   /* then the fight starts */
#define LONG_AGO      1000.0f     /* seconds: every animation has ended */

/* ---- looks -------------------------------------------------------------- *
 * What the sim does not say, read off the difference one tick makes. A unit faces
 * the nearest foe within its reach, else the way it moved, and turns toward that at
 * a capped rate so crowd shoves don't make it twitch. Attacks and steps go by sim
 * ticks, so they keep up with the fight speed; everything else is in real time, so
 * it shows at any speed. */

static float angle_of(float dx, float dy) { return atan2f(dy, dx) * RAD2DEG; }

static void leave_mark(Marks *m, int32_t x, int32_t y, int value)
{
    m->at[m->n++ % MAX_MARKS] = (Mark){ .x = px_of(x), .y = px_of(y), .value = value, .seed = GetRandomValue(0, 999) };
}

static void look_after_tick(Fight *f, int i)
{
    const Sim *s = &f->sim;
    const Unit *u = &s->u[i], *was = &f->was.u[i];
    Look *l = &f->look[i];
    if (u->hp < was->hp) {
        l->hurt = 0;
        leave_mark(&f->numbers, u->x, u->y, was->hp - u->hp);
    }
    if (!u->alive) return;
    int foe = s->outcome == OUTCOME_RUNNING ? sim_foe_in_reach(s, u) : -1;
    float dx = px_of(u->x - was->x), dy = px_of(u->y - was->y), moved = hypotf(dx, dy);
    l->fighting = foe >= 0;
    l->attacked = u->cd > was->cd ? 0 : l->attacked + 1;
    l->walked += moved;
    l->gait += ((!l->fighting && moved > 0) - l->gait) * GAIT_PER_TICK;

    float want = l->fighting ? angle_of(s->u[foe].x - u->x, s->u[foe].y - u->y) : moved > 0 ? angle_of(dx, dy) : l->angle;
    l->angle += fmaxf(-TURN_PER_TICK, fminf(TURN_PER_TICK, remainderf(want - l->angle, 360.0f)));
}

static void tick(Fight *f)
{
    f->was = f->sim;
    sim_step(&f->sim);
    for (int i = 0; i < f->sim.nu; i++) look_after_tick(f, i);
    for (int i = 0; i < MAX_PROJ; i++) {
        const Proj *p = &f->sim.pr[i];
        if (f->was.pr[i].alive && !p->alive && p->splash) leave_mark(&f->craters, p->x, p->y, p->splash);
        f->flown[i] = p->alive ? f->flown[i] + 1 : 0;
    }
}

static void age_marks(Marks *m, float seconds)
{
    for (int i = 0; i < MAX_MARKS; i++) m->at[i].age += seconds;
}

static void age(Fight *f, float seconds)
{
    for (int i = 0; i < f->sim.nu; i++) {
        const Unit *u = &f->sim.u[i];
        Look *l = &f->look[i];
        l->hurt += seconds;
        if (!u->alive) l->dead += seconds;
        l->bar += ((float)u->hp / sim_def(&f->sim, u)->hp - l->bar) * (1 - expf(-BAR_DRAIN * seconds));
    }
    age_marks(&f->numbers, seconds);
    age_marks(&f->craters, seconds);
    if (f->sim.outcome != OUTCOME_RUNNING) f->over += seconds;
}

static void restart(Fight *f)
{
    *f = (Fight){ .start = f->start, .was = f->start, .sim = f->start, .seat = f->seat, .from = f->from, .speed_shift = f->speed_shift };
    for (int i = 0; i < f->sim.nu; i++)
        f->look[i] = (Look){ .angle = f->sim.u[i].team == TEAM_RED ? 0.0f : 180.0f, .hurt = LONG_AGO, .bar = 1,
                             .attacked = (int)LONG_AGO * TICK_HZ };
}

void start_fight(Game *g, const Sim *start, Seat seat)
{
    g->fight = (Fight){ .start = *start, .seat = seat, .from = g->mode, .speed_shift = g->settings.v[SET_FIGHT_SPEED] };
    restart(&g->fight);
    g->mode = MODE_FIGHT;
}

/* The screen shows the way from the last tick to this one: f->acc is how much of it. */
static Vector2 unit_at(const Fight *f, int i)
{
    const Unit *was = &f->was.u[i], *u = &f->sim.u[i];
    return Vector2Lerp((Vector2){ px_of(was->x), px_of(was->y) }, (Vector2){ px_of(u->x), px_of(u->y) }, f->acc);
}

static void draw_hp_bar(float cx, float cy, float hpfrac, float trail, HpBars shown)
{
    if (shown == HP_BARS_OFF || (shown == HP_BARS_DAMAGED && hpfrac >= 1.0f)) return;
    const float W = 10 * BIG_PX, H = 2 * BIG_PX;
    float x = cx - W / 2, y = cy - 18;
    DrawRectangleRec((Rectangle){ x, y, W, H }, (Color){ 30, 30, 30, 220 });
    DrawRectangleRec((Rectangle){ x, y, W * trail, H }, (Color){ 255, 236, 170, 255 });
    DrawRectangleRec((Rectangle){ x, y, W * hpfrac, H }, (Color){ 90, 230, 90, 255 });
}

/* A dead unit swells, white, then bursts into pieces of its team's colour. */
static void draw_death(const Unit *u, const Look *l, Color team)
{
    enum { PIECES = 7 };
    float cx = px_of(u->x), cy = px_of(u->y);
    if (l->dead < SWELL_S) {
        float size = 1 + 0.4f * l->dead / SWELL_S;
        draw_posed(u->type, u->goal, WHITE, l->angle, (Vector2){ cx, cy }, (Pose){ .len = size, .wid = size });
        return;
    }
    float t = (l->dead - SWELL_S) / PIECES_S;      /* 0 = pops now, 1 = the pieces are gone */
    if (t >= 1) return;
    float radius = px_of(UNIT_DEFS[u->type].radius), dist = radius * (0.7f + 1.5f * (1 - (1 - t) * (1 - t)));
    Color col = ColorLerp(WHITE, team, fminf(1.0f, t / 0.4f));
    for (int i = 0; i < PIECES; i++) {
        float dir = (l->angle + i * 360.0f / PIECES) * DEG2RAD;
        DrawPoly((Vector2){ cx + cosf(dir) * dist, cy + sinf(dir) * dist }, 4, radius * 0.38f * (1 - t),
                 i * 40 + t * 180, col);
    }
}

/* seconds since unit i began to drop in; the ones nearest the middle go first */
static float dropping(const Fight *f, int i)
{
    float from_middle = fabsf(px_of(f->sim.u[i].x) / (MAP_PX / 2.0f) - 1);
    return f->opened - DROP_WAVE_S * from_middle;
}

static int has_won(const Sim *s, const Unit *u)
{
    return s->outcome == (u->team == TEAM_RED ? OUTCOME_RED_WINS : OUTCOME_BLUE_WINS);
}

static void draw_unit(const Fight *f, int i, HpBars bars)
{
    const Sim *s = &f->sim;
    const Unit *u = &s->u[i];
    const UnitDef *d = sim_def(s, u);
    const Look *l = &f->look[i];
    float drop = dropping(f, i);
    if (drop < 0) return;
    Vector2 at = unit_at(f, i);
    Color team = team_color(u->team);
    Attack a = { (l->attacked + f->acc) / TICK_HZ, l->fighting ? fmaxf(0, u->cd - f->acc) / TICK_HZ : LONG_AGO };
    float to_go = Vector2Distance(at, (Vector2){ px_of(u->x), px_of(u->y) });

    Pose p = pose_add(attack_pose(u->type, a), flinch(l->hurt));
    p = pose_add(p, waddle(l->walked - to_go, l->gait));
    p = pose_add(p, drop_in(drop));
    if (has_won(s, u)) p = pose_add(p, cheer(f->over));
    draw_afterimages(u->type, u->goal, team, l->angle, at, a);
    draw_posed(u->type, u->goal, ColorLerp(WHITE, team, fminf(1, l->hurt / HURT_FADE_S)), l->angle, at, p);
    draw_hp_bar(at.x, at.y - p.lift - (d->size - 1) * TILE / 2.0f, (float)u->hp / d->hp, l->bar, bars);
}

static void draw_shot(const Proj *p, int ticks_flown, float acc)
{
    float flown = ticks_flown - 1 + acc, left = p->life + 1 - acc;
    Vector2 v = { px_of(p->vx), px_of(p->vy) };
    Vector2 now = { px_of(p->x) - v.x * (1 - acc), px_of(p->y) - v.y * (1 - acc) };
    Vector2 from = Vector2Subtract(now, Vector2Scale(v, flown));
    if (p->splash) draw_boulder(from, Vector2Add(now, Vector2Scale(v, left)), flown / (flown + left));
    else draw_streak(from, now);
}

static void draw_shots(const Fight *f, int boulders)
{
    for (int i = 0; i < MAX_PROJ; i++) {
        const Proj *p = &f->sim.pr[i];
        if (p->alive && (p->splash > 0) == boulders) draw_shot(p, f->flown[i], f->acc);
    }
}

static int marks_kept(const Marks *m) { return m->n < MAX_MARKS ? m->n : MAX_MARKS; }

static Vector2 shake_of(const Marks *craters)
{
    return craters->n ? landing_shake(craters->at[(craters->n - 1) % MAX_MARKS].age) : (Vector2){ 0 };
}

void draw_fight_board(const Game *g)
{
    const Fight *f = &g->fight;
    const Sim *s = &f->sim;
    Vector2 shake = shake_of(&f->craters);
    rlPushMatrix();
    rlTranslatef(shake.x, shake.y, 0);
    draw_map(s->map);
    for (int i = 0; i < marks_kept(&f->craters); i++) {
        const Mark *m = &f->craters.at[i];
        draw_crater((Vector2){ m->x, m->y }, px_of(m->value), m->seed, m->age);
    }
    draw_shots(f, 0);
    for (int i = 0; i < s->nu; i++)
        if (s->u[i].alive) draw_unit(f, i, g->settings.v[SET_HP_BARS]);
    for (int i = 0; i < s->nu; i++) {
        const Look *l = &f->look[i];
        if (!s->u[i].alive) draw_death(&s->u[i], l, team_color(s->u[i].team));
        draw_sparks(unit_at(f, i), l->angle, l->hurt);
    }
    draw_shots(f, 1);
    for (int i = 0; i < marks_kept(&f->craters); i++) {
        const Mark *m = &f->craters.at[i];
        draw_landing((Vector2){ m->x, m->y }, px_of(m->value), m->age);
    }
    for (int i = 0; i < marks_kept(&f->numbers); i++) {
        const Mark *m = &f->numbers.at[i];
        draw_damage((Vector2){ m->x, m->y }, m->value, m->seed, m->age);
    }
    rlPopMatrix();
}

void draw_fight(const Game *g)
{
    const Fight *f = &g->fight;
    const Sim *s = &f->sim;
    int alive[2] = { 0, 0 };
    for (int i = 0; i < s->nu; i++) if (s->u[i].alive) alive[s->u[i].team]++;

    int y = MAP_PY + 6;
    static const char *SEAT_TXT[SEAT_COUNT] = {
        [SEAT_RED] = "you are RED, left", [SEAT_BLUE] = "you are BLUE, right",
        [SEAT_MIRROR] = "mirror match: same army on both sides", [SEAT_NONE] = "sandbox",
    };
    DrawText(TextFormat("FIGHT  t=%.1fs  speed x%d%s   red %d  vs  blue %d   (%s)",
             s->tick / (float)TICK_HZ, 1 << f->speed_shift, f->paused ? " (paused)" : "",
             alive[TEAM_RED], alive[TEAM_BLUE], SEAT_TXT[f->seat]),
             8, y, 18, RAYWHITE);
    DrawText("SPACE pause   UP/DOWN speed   R restart   ESC back to placement", 8, y + 26, 14, LIGHTGRAY);
    if (g->settings.v[SET_CHECKSUM] == CHECKSUM_ON)
        DrawText(TextFormat("sim checksum %08X (should match on both PCs)", sim_checksum(s)),
                 8, y + 46, 14, LIGHTGRAY);
    if (s->outcome != OUTCOME_RUNNING) {
        static const char *VERDICT_TXT[VERDICT_COUNT] = {
            [VERDICT_WIN] = "YOU WIN", [VERDICT_LOSE] = "YOU LOSE", [VERDICT_DRAW] = "DRAW",
            [VERDICT_RED_WINS] = "RED WINS", [VERDICT_BLUE_WINS] = "BLUE WINS",
        };
        const char *txt = VERDICT_TXT[lobby_verdict(f->seat, s->outcome)];
        Color c = s->outcome == OUTCOME_DRAW ? RAYWHITE : team_color(s->outcome == OUTCOME_RED_WINS ? TEAM_RED : TEAM_BLUE);
        int w = MeasureText(txt, 64);
        DrawRectangle(MAP_PX / 2 - w / 2 - 20, MAP_PY / 2 - 44, w + 40, 88, (Color){ 0, 0, 0, 190 });
        DrawText(txt, MAP_PX / 2 - w / 2, MAP_PY / 2 - 32, 64, c);
    }
}

void update_fight(Game *g)
{
    Fight *f = &g->fight;
    if (IsKeyPressed(KEY_ESCAPE)) { g->mode = f->from; return; }
    if (IsKeyPressed(KEY_R)) { restart(f); return; }
    if (IsKeyPressed(KEY_SPACE)) f->paused = !f->paused;
    if (IsKeyPressed(KEY_UP)   && f->speed_shift < MAX_SPEED_SHIFT) f->speed_shift++;
    if (IsKeyPressed(KEY_DOWN) && f->speed_shift > 0)               f->speed_shift--;
    if (f->paused) return;
    if (f->opened < OPENING_S) { f->opened += GetFrameTime(); return; }
    f->acc += GetFrameTime() * TICK_HZ * (1 << f->speed_shift);
    for (int ticks = 0; f->acc >= 1.0f && ticks < 200; ticks++) { tick(f); f->acc -= 1.0f; }
    if (f->acc >= 1.0f) f->acc = 0;                 /* too far behind: drop the backlog */
    age(f, GetFrameTime());
}
