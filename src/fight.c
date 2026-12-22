/* fight.c - the fight screen: runs the sim, and draws it with some life of its own. */
#include "game.h"
#include "draw.h"
#include "rlgl.h"
#include <math.h>

#define MAX_SPEED_SHIFT (FIGHT_SPEED_COUNT - 1)   /* fight speed = 1 << shift */
#define TURN_PER_TICK 20.0f       /* degrees a unit is drawn turning per sim tick, at most */
#define HURT_FADE_S   0.25f       /* seconds a hurt unit takes to fade from white back to its colour */
#define SWELL_S       0.10f       /* seconds a dying unit swells before it pops... */
#define PIECES_S      0.30f       /* ...and its pieces fly */

/* ---- looks -------------------------------------------------------------- *
 * A unit faces the nearest foe within its reach, else the way it moved, and
 * turns toward that at a capped rate so crowd shoves don't make it twitch. When
 * hurt it turns white and fades back, and when it dies it pops: both in real time,
 * so they show at any speed. */

static float angle_of(int64_t dx, int64_t dy) { return atan2f((float)dy, (float)dx) * RAD2DEG; }

static void looks_init(Fight *f)
{
    for (int i = 0; i < f->sim.nu; i++) {
        const Unit *u = &f->sim.u[i];
        f->look[i] = (Look){ .angle = u->team == TEAM_RED ? 0.0f : 180.0f, .x = u->x, .y = u->y, .hp = u->hp };
    }
}

static void turn_toward_action(const Sim *s, const Unit *u, Look *l, int ticks)
{
    float want = l->angle;
    int foe = sim_foe_in_reach(s, u);
    if (foe >= 0) want = angle_of(s->u[foe].x - u->x, s->u[foe].y - u->y);
    else if (u->x != l->x || u->y != l->y) want = angle_of(u->x - l->x, u->y - l->y);
    float turn = remainderf(want - l->angle, 360.0f), most = TURN_PER_TICK * ticks;
    l->angle += turn > most ? most : turn < -most ? -most : turn;
}

/* after a frame of `seconds` that ran `ticks` sim steps */
static void looks_update(Fight *f, int ticks, float seconds)
{
    for (int i = 0; i < f->sim.nu; i++) {
        const Unit *u = &f->sim.u[i];
        Look *l = &f->look[i];
        l->white = u->hp < l->hp ? 1.0f : fmaxf(0.0f, l->white - seconds / HURT_FADE_S);
        l->dead = u->alive ? 0.0f : l->dead + seconds;
        if (ticks && u->alive) turn_toward_action(&f->sim, u, l, ticks);
        l->x = u->x; l->y = u->y; l->hp = u->hp;
    }
}

static void restart(Fight *f)
{
    f->sim = f->start;
    f->paused = 0;
    f->acc = 0;
    looks_init(f);
}

void start_fight(Game *g, const Sim *start, Seat seat)
{
    g->fight = (Fight){ .start = *start, .seat = seat, .from = g->mode, .speed_shift = g->settings.v[SET_FIGHT_SPEED] };
    restart(&g->fight);
    g->mode = MODE_FIGHT;
}

static void draw_hp_bar(float cx, float cy, float hpfrac, HpBars shown)
{
    if (shown == HP_BARS_OFF || (shown == HP_BARS_DAMAGED && hpfrac >= 1.0f)) return;
    DrawRectangle((int)cx - 10, (int)cy - 17, 20, 3, (Color){ 30, 30, 30, 220 });
    DrawRectangle((int)cx - 10, (int)cy - 17, (int)(20 * hpfrac), 3, (Color){ 90, 230, 90, 255 });
}

/* A dead unit swells, white, then bursts into pieces of its team's colour. */
static void draw_death(const Unit *u, const Look *l, Color team)
{
    enum { PIECES = 7 };
    float cx = px_of(u->x), cy = px_of(u->y);
    if (l->dead < SWELL_S) {
        float size = 1 + 0.4f * l->dead / SWELL_S;
        rlPushMatrix();
        rlTranslatef(cx, cy, 0);
        rlScalef(size, size, 1);
        draw_shape(u->type, u->goal, WHITE, l->angle, 0, 0);
        rlPopMatrix();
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

void draw_fight(const Game *g)
{
    const Fight *f = &g->fight;
    const Sim *s = &f->sim;
    draw_map(s->map);
    for (int i = 0; i < s->nu; i++) {
        const Unit *u = &s->u[i];
        if (!u->alive) continue;
        const UnitDef *d = &UNIT_DEFS[u->type];
        float cx = px_of(u->x), cy = px_of(u->y);
        const Look *l = &f->look[i];
        draw_shape(u->type, u->goal, ColorLerp(team_color(u->team), WHITE, l->white), l->angle, cx, cy);
        draw_hp_bar(cx, cy - (d->size - 1) * TILE / 2.0f, (float)u->hp / d->hp, g->settings.v[SET_HP_BARS]);
    }
    for (int i = 0; i < s->nu; i++)
        if (!s->u[i].alive) draw_death(&s->u[i], &f->look[i], team_color(s->u[i].team));
    for (int i = 0; i < MAX_PROJ; i++) {
        const Proj *p = &s->pr[i];
        if (p->alive) DrawCircle((int)px_of(p->x), (int)px_of(p->y), p->splash ? 6 : 3, YELLOW);
    }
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
    f->acc += GetFrameTime() * TICK_HZ * (1 << f->speed_shift);
    int ticks = 0;
    while (f->acc >= 1.0f && ticks < 200) { sim_step(&f->sim); f->acc -= 1.0f; ticks++; }
    if (f->acc >= 1.0f) f->acc = 0;                 /* too far behind: drop the backlog */
    looks_update(f, ticks, GetFrameTime());
}
