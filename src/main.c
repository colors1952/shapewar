/*
 * main.c - 2D top-down front end (raylib): the menus, then maps input to
 * Lobby actions and draws the Lobby / Sim; all game rules live in lobby.c, world.c and sim.c.
 * A 3D view later = replace the draw_* functions with Camera3D + DrawCube /
 * DrawSphere / DrawModel calls that use the same unit positions (x/FIX, y/FIX)
 * plus a height. Nothing in the core needs to change.
 */
#include "raylib.h"
#include "rlgl.h"
#include "sim.h"
#include "armycode.h"
#include "lobby.h"
#include "settings.h"
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define TILE   24
#define MAP_PX (MAP_W * TILE)
#define MAP_PY (MAP_H * TILE)
#define HUD_H  132
#define WIN_H  (MAP_PY + HUD_H)
#define MAX_SPEED_SHIFT (FIGHT_SPEED_COUNT - 1)   /* fight speed = 1 << shift */
#define REPO_URL "github.com/colors1952/shapewar"
#define TURN_PER_TICK 20.0f       /* degrees a unit is drawn turning per sim tick, at most */
#define HURT_FADE_S   0.25f       /* seconds a hurt unit takes to fade from white back to its colour */
#define SWELL_S       0.10f       /* seconds a dying unit swells before it pops... */
#define PIECES_S      0.30f       /* ...and its pieces fly */

typedef enum {
    MODE_MENU, MODE_INFO, MODE_QUIT, MODE_SETTINGS, MODE_VIDEO, MODE_INTERFACE, MODE_GAMEPLAY,
    MODE_PLACE, MODE_TYPE_CODE, MODE_FIGHT, MODE_COUNT
} Mode;

typedef struct {                   /* how a unit is drawn, beyond what the sim knows */
    float   angle;                 /* degrees, 0 = +x, screen y down */
    float   white;                 /* 1 = just hurt, fading to 0 */
    float   dead;                  /* seconds since it died, 0 while alive */
    int32_t x, y;                  /* where it stood... */
    int     hp;                    /* ...and its hp at the last update */
} Look;

typedef struct {                   /* MODE_FIGHT */
    Sim     sim;
    Look    look[MAX_UNITS];       /* by unit index, like sim.u */
    Seat    seat;
    int     speed_shift, paused;
    float   acc;                   /* ticks owed to the sim */
} Fight;

typedef struct {                   /* MODE_TYPE_CODE text field */
    char text[200];
    int  len;
} Input;

typedef struct {
    Mode     mode;
    Lobby    lobby;
    UnitType sel;                  /* unit type to place... */
    Goal     sel_goal;             /* ...and its order */
    Fight    fight;
    Input    input;
    Settings settings;
    char     settings_path[512];
    char     status[200];
    uint32_t rng;
    int      quit;                 /* the main loop stops after this frame */
} Game;

typedef struct Button Button;
struct Button {
    const char *label;             /* NULL = labelled by `setting` and its value */
    void (*press)(Game *, const Button *);  /* NULL = not built yet: drawn dimmed, can't be clicked */
    Mode        to;                /* for go */
    SettingId   setting;           /* for change_setting */
    KeyboardKey key;               /* also pressed by this key; KEY_NULL = mouse only */
};

typedef struct {                   /* the menu modes: a title over a column of buttons */
    const char   *title;
    const char   *subtitle;        /* NULL = none */
    const Button *b;
    int           n;
} Menu;

static const Color RED_C   = { 232, 74, 74, 255 };
static const Color BLUE_C  = { 74, 126, 240, 255 };
static const Color MINE_C  = { 236, 196, 70, 255 };   /* your army before a side is decided */
static const Color GOOD_C  = { 140, 230, 140, 255 };
static const Color NOTE_C  = { 255, 210, 120, 255 };

/* raylib's built-in 'S' is its '5' made one pixel wider, so the two can't be
 * told apart in an army code. Notched corners make it read as curved: the same
 * trick the font already uses to tell 'B' from '8'. '#' = ink; same 6x10
 * cell as the original glyph. NULL-terminated. */
static const char *const GLYPH_S[] = {
    "......",
    ".#####",
    "#.....",
    "#.....",
    ".####.",
    ".....#",
    ".....#",
    "#####.",
    "......",
    "......",
    NULL
};

/* Redraw one glyph of a loaded font in place; rows (NULL-terminated) must
 * match its cell exactly. */
static void set_glyph(Font f, int ch, const char *const rows[])
{
    Rectangle r = f.recs[GetGlyphIndex(f, ch)];
    Image img = GenImageColor((int)r.width, (int)r.height, (Color){ 255, 255, 255, 0 });
    for (int y = 0; y < img.height; y++) {
        assert(rows[y] && strlen(rows[y]) == (size_t)img.width);
        for (int x = 0; x < img.width; x++)
            if (rows[y][x] == '#') ImageDrawPixel(&img, x, y, WHITE);
    }
    assert(rows[img.height] == NULL);
    ImageFormat(&img, f.texture.format);
    UpdateTextureRec(f.texture, r, img.data);
    UnloadImage(img);
}

static void say(Game *g, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g->status, sizeof g->status, fmt, ap);
    va_end(ap);
}

static int ctrl_down(void) { return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL); }

static int mouse_tile(int *tx, int *ty)
{
    Vector2 m = GetMousePosition();
    if (m.x < 0 || m.y < 0 || m.x >= MAP_PX || m.y >= MAP_PY) return 0;
    *tx = (int)m.x / TILE; *ty = (int)m.y / TILE;
    return 1;
}

/* "ABCD EFGH ..." so a code is easy to read aloud or copy by hand */
static const char *group4(const char *h, char *out, size_t cap)
{
    size_t o = 0;
    for (int i = 0; h[i] && o + 2 < cap; i++) {
        if (i && i % 4 == 0) out[o++] = ' ';
        out[o++] = h[i];
    }
    out[o] = 0;
    return out;
}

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

/* ---- actions ------------------------------------------------------------ */
/* Pick the type to place, with its default order; picking it again switches
 * between that and GOAL_NEAREST. */
static void select_unit(Game *g, UnitType t)
{
    static const char *ORDER_TXT[GOAL_COUNT] = {
        [GOAL_NEAREST] = "charge the nearest enemy", [GOAL_FLANK] = "flank, archers and catapults first",
    };
    Goal usual = UNIT_DEFS[t].goal;
    g->sel_goal = g->sel == t && g->sel_goal == usual ? GOAL_NEAREST : usual;
    g->sel = t;
    if (usual != GOAL_NEAREST)
        say(g, "%s order: %s. Press %d again to switch.", UNIT_DEFS[t].name, ORDER_TXT[g->sel_goal], t + 1);
}

/* what a click on tile (tx,ty) places: a big unit that would stick out of your
 * half at the top or front is moved back in */
static Placement selected_at(const Game *g, int tx, int ty)
{
    int size = UNIT_DEFS[g->sel].size;
    if (tx == HALF_W - 1) tx = HALF_W - size;
    if (ty < size - 1) ty = size - 1;
    return (Placement){ (uint8_t)g->sel, (uint8_t)tx, (uint8_t)ty, (uint8_t)g->sel_goal };
}

static int import_text(Game *g, const char *text)
{
    const char *err = lobby_import(&g->lobby, text);
    if (err) { say(g, "Opponent's army code rejected: %s.", err); return 0; }
    say(g, "Opponent loaded on map %s. Press SPACE to fight.", MAP_NAMES[g->lobby.rules.mapid]);
    return 1;
}

static void paste_code(Game *g)
{
    const char *clip = GetClipboardText();
    if (!clip || !*clip) say(g, "Clipboard is empty.");
    else import_text(g, clip);
}

static void copy_my_code(Game *g)
{
    char h[CODE_BUF];
    if (!lobby_code(&g->lobby, h)) { say(g, "Nothing to copy yet: place some shapes first."); return; }
    SetClipboardText(h);
    say(g, "Copied your army code to the clipboard.");
}

static void random_opponent(Game *g)
{
    char h[CODE_BUF] = "";   /* stays empty if the army came out empty */
    lobby_random_opponent(&g->lobby, &g->rng);
    lobby_opp_code(&g->lobby, h);
    say(g, "Random opponent created (%s)", h);
}

static void start_fight(Game *g, int speed_shift)
{
    Fight f = { .speed_shift = speed_shift };
    const char *err = lobby_start(&g->lobby, &f.sim, &f.seat);
    if (err) { say(g, "Can't fight yet: %s. (Ctrl+V or H loads an army code, R a random opponent.)", err); return; }
    looks_init(&f);
    g->fight = f;
    g->mode = MODE_FIGHT;
}

static void go(Game *g, const Button *b)        { g->mode = b->to; }
static void quit_game(Game *g, const Button *b) { (void)b; g->quit = 1; }
static void open_repo(Game *g, const Button *b) { (void)g; (void)b; OpenURL("https://" REPO_URL); }

static void change_setting(Game *g, const Button *b)
{
    settings_cycle(&g->settings, b->setting);
    if (!settings_save(&g->settings, g->settings_path))
        TraceLog(LOG_WARNING, "could not save settings to %s", g->settings_path);
}

#define GO(text, mode, k)  { .label = text, .press = go, .to = mode, .key = k }
#define BACK_TO(mode)      GO("BACK [ESC]", mode, KEY_ESCAPE)
#define SETTING(id)        { .press = change_setting, .setting = id }
#define NOT_BUILT(text)    { .label = text }

static const Button MAIN_BUTTONS[] = {
    GO("MULTIPLAYER", MODE_PLACE, KEY_NULL), NOT_BUILT("SINGLEPLAYER"),
    GO("SETTINGS", MODE_SETTINGS, KEY_NULL), GO("INFO", MODE_INFO, KEY_NULL),
    GO("QUIT [ESC]", MODE_QUIT, KEY_ESCAPE),
};
static const Button INFO_BUTTONS[] = { { .label = REPO_URL, .press = open_repo }, BACK_TO(MODE_MENU) };
static const Button QUIT_BUTTONS[] = {
    { .label = "YES [ENTER]", .press = quit_game, .key = KEY_ENTER }, GO("NO [ESC]", MODE_MENU, KEY_ESCAPE),
};
static const Button SETTINGS_BUTTONS[] = {
    GO("VIDEO", MODE_VIDEO, KEY_NULL), NOT_BUILT("SOUND"),
    GO("INTERFACE", MODE_INTERFACE, KEY_NULL), GO("GAMEPLAY", MODE_GAMEPLAY, KEY_NULL),
    BACK_TO(MODE_MENU),
};
static const Button VIDEO_BUTTONS[] = { SETTING(SET_FULLSCREEN), BACK_TO(MODE_SETTINGS) };
static const Button INTERFACE_BUTTONS[] = {
    SETTING(SET_HP_BARS), SETTING(SET_CHECKSUM), BACK_TO(MODE_SETTINGS),
};
static const Button GAMEPLAY_BUTTONS[] = { SETTING(SET_FIGHT_SPEED), BACK_TO(MODE_SETTINGS) };

#define MENU(title, subtitle, buttons) \
    &(Menu){ title, subtitle, buttons, sizeof buttons / sizeof buttons[0] }
/* NULL = not a menu: the mode has its own MODES entry */
static const Menu *const MENU_OF[MODE_COUNT] = {
    [MODE_MENU]      = MENU("SHAPEWAR", NULL, MAIN_BUTTONS),
    [MODE_INFO]      = MENU("INFO", "Shapewar is free and open source software. Get the source code here:",
                            INFO_BUTTONS),
    [MODE_QUIT]      = MENU("QUIT?", NULL, QUIT_BUTTONS),
    [MODE_SETTINGS]  = MENU("SETTINGS", NULL, SETTINGS_BUTTONS),
    [MODE_VIDEO]     = MENU("VIDEO", NULL, VIDEO_BUTTONS),
    [MODE_INTERFACE] = MENU("INTERFACE", NULL, INTERFACE_BUTTONS),
    [MODE_GAMEPLAY]  = MENU("GAMEPLAY", "Speed every fight starts at. UP/DOWN still changes it.",
                            GAMEPLAY_BUTTONS),
};

/* shared by update_menu and draw_menu so clicks land where buttons are drawn */
static Rectangle button_rect(int i)
{
    return (Rectangle){ MAP_PX / 2 - 280, 250 + i * 76, 560, 60 };
}

static int button_hot(const Menu *m, int i)
{
    return m->b[i].press && CheckCollisionPointRec(GetMousePosition(), button_rect(i));
}

static int button_pressed(const Menu *m, int i)
{
    const Button *b = &m->b[i];
    return b->press && ((button_hot(m, i) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) ||
                        (b->key != KEY_NULL && IsKeyPressed(b->key)));
}

static void input_append(Input *in, char c)
{
    if (c > 32 && c < 127 && in->len < (int)sizeof in->text - 1) {
        in->text[in->len++] = c;
        in->text[in->len] = 0;
    }
}

/* ---- drawing ------------------------------------------------------------ */
static void draw_map(const Map *m)
{
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            int px = x * TILE, py = y * TILE;
            Color grass = ((x + y) & 1) ? (Color){ 52, 92, 56, 255 } : (Color){ 56, 98, 60, 255 };
            switch (m->t[y][x]) {
            case T_WATER:
                DrawRectangle(px, py, TILE, TILE, (Color){ 40, 90, 150, 255 });
                DrawLine(px + 4, py + 8, px + 12, py + 8, (Color){ 90, 140, 200, 255 });
                DrawLine(px + 10, py + 16, px + 19, py + 16, (Color){ 90, 140, 200, 255 });
                break;
            case T_FOREST:
                DrawRectangle(px, py, TILE, TILE, grass);
                DrawCircle(px + 8, py + 9, 7, (Color){ 24, 70, 34, 255 });
                DrawCircle(px + 16, py + 14, 7, (Color){ 30, 80, 40, 255 });
                break;
            case T_BUILDING:
                DrawRectangle(px, py, TILE, TILE, (Color){ 110, 106, 100, 255 });
                DrawRectangleLines(px + 1, py + 1, TILE - 2, TILE - 2, (Color){ 70, 66, 62, 255 });
                break;
            default:
                DrawRectangle(px, py, TILE, TILE, grass);
                break;
            }
        }
}

/* Draws a unit's body, centred on c; angle 0 = facing +x. */
typedef void (*DrawBody)(Vector2 c, float angle, Color col, Color edge);

static void body_circle(Vector2 c, float angle, Color col, Color edge)
{
    (void)angle;
    DrawCircle((int)c.x, (int)c.y, 9, col);
    DrawCircleLines((int)c.x, (int)c.y, 9, edge);
}
static void body_triangle(Vector2 c, float angle, Color col, Color edge)
{
    DrawPoly(c, 3, 11, angle, col);
    DrawPolyLines(c, 3, 11, angle, edge);
}
static void body_square(Vector2 c, float angle, Color col, Color edge)
{
    DrawPoly(c, 4, 14, angle + 45, col);
    DrawPolyLines(c, 4, 14, angle + 45, edge);
}

static void body_pentagon(Vector2 c, float angle, Color col, Color edge)
{
    DrawPoly(c, 5, 22, angle, col);
    DrawPolyLines(c, 5, 22, angle, edge);
}

enum { MAX_OUTLINE = 6 };

/* A body with a tip at outline[0], the rest of it in order around the edge, every
 * point in straight view of the tip. */
static void draw_arrowhead(const Vector2 *outline, int n, Vector2 c, float angle, Color col, Color edge)
{
    float cs = cosf(angle * DEG2RAD), sn = sinf(angle * DEG2RAD);
    Vector2 p[MAX_OUTLINE];
    assert(n <= MAX_OUTLINE);
    for (int i = 0; i < n; i++)
        p[i] = (Vector2){ c.x + outline[i].x * cs - outline[i].y * sn, c.y + outline[i].x * sn + outline[i].y * cs };
    for (int i = 1; i + 1 < n; i++) DrawTriangle(p[0], p[i], p[i + 1], col);   /* counter-clockwise on screen, as raylib needs */
    for (int i = 0; i < n; i++) DrawLineV(p[i], p[(i + 1) % n], edge);
}
/* flanking: two spikes at the back */
static void body_dart(Vector2 c, float angle, Color col, Color edge)
{
    static const Vector2 OUTLINE[] = { { 12, 0 }, { -9, -10 }, { -3, 0 }, { -9, 10 } };
    draw_arrowhead(OUTLINE, sizeof OUTLINE / sizeof OUTLINE[0], c, angle, col, edge);
}
/* charging: a third spike between them */
static void body_dart_charge(Vector2 c, float angle, Color col, Color edge)
{
    static const Vector2 OUTLINE[] = { { 12, 0 }, { -9, -10 }, { -4, -4 }, { -12, 0 }, { -4, 4 }, { -9, 10 } };
    draw_arrowhead(OUTLINE, sizeof OUTLINE / sizeof OUTLINE[0], c, angle, col, edge);
}

/* by type, then order: one entry for each order army_validate lets the type have */
static const DrawBody DRAW_BODY[][GOAL_COUNT] = {
    [U_CIRCLE]   = { [GOAL_NEAREST] = body_circle },
    [U_TRIANGLE] = { [GOAL_NEAREST] = body_triangle },
    [U_SQUARE]   = { [GOAL_NEAREST] = body_square },
    [U_DART]     = { [GOAL_NEAREST] = body_dart_charge, [GOAL_FLANK] = body_dart },
    [U_CATAPULT] = { [GOAL_NEAREST] = body_pentagon },
};
_Static_assert(sizeof DRAW_BODY / sizeof DRAW_BODY[0] == U_TYPES, "every unit type needs a DRAW_BODY entry");

static void draw_shape(UnitType type, Goal goal, Color col, float angle, float cx, float cy)
{
    DRAW_BODY[type][goal]((Vector2){ cx, cy }, angle, col, (Color){ 15, 15, 20, 255 });
}

static Color team_color(Team team) { return team == TEAM_RED ? RED_C : BLUE_C; }

static float px_of(int32_t p) { return (float)p * TILE / FIX; }   /* sub-units -> pixels */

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

static void draw_placement(Placement p)
{
    draw_shape(p.type, p.goal, MINE_C, 0, px_of(place_center_x(p)), px_of(place_center_y(p)));
}

/* the map, your army and the HUD: what both lobby modes show */
static void draw_lobby(const Game *g)
{
    const Lobby *l = &g->lobby;
    draw_map(map_get(l->rules.mapid));
    /* you always place on the left half; shade the other one */
    DrawRectangle(HALF_W * TILE, 0, HALF_W * TILE, MAP_PY, (Color){ 0, 0, 0, 120 });
    DrawRectangle(MAP_PX / 2 - 1, 0, 2, MAP_PY, WHITE);
    for (int i = 0; i < l->mine.n; i++) draw_placement(l->mine.p[i]);

    int y = MAP_PY + 6;
    DrawText(TextFormat("PLACEMENT  map: %s   budget: %d/%d", MAP_NAMES[l->rules.mapid],
             army_cost(&l->mine), l->rules.budget), 8, y, 18, RAYWHITE);
    if (l->opp.n)
        DrawText(TextFormat("opponent loaded: %d units", l->opp.n), MAP_PX - 190, y + 2, 14, NOTE_C);
    y += 24;
    int x = 8;
    for (UnitType t = 0; t < U_TYPES; t++) {
        const UnitDef *d = &UNIT_DEFS[t];
        const char *label = TextFormat("[%d] %s %dpt %dhp %ddmg", t + 1, d->name, d->cost, d->hp, d->dmg);
        DrawText(label, x, y, 14, t == g->sel ? YELLOW : LIGHTGRAY);
        x += MeasureText(label, 14) + 14;
    }
    y += 20;
    DrawText("LMB place  RMB remove  C clear  M next map  R random opponent   4 again: darts flank/charge   ESC menu",
             8, y, 14, LIGHTGRAY);
    y += 18;
    DrawText("H type OPPONENT code   Ctrl+C copy yours   Ctrl+V paste theirs   SPACE fight", 8, y, 14, LIGHTGRAY);
    y += 22;
    char h[CODE_BUF], grouped[CODE_BUF * 2];
    const char *shown = lobby_code(l, h) ? group4(h, grouped, sizeof grouped) : "(place some shapes)";
    DrawText(TextFormat("your army code: %s", shown), 8, y, 20, GOOD_C);
    y += 22;
    DrawText(g->status, 8, y, 14, NOTE_C);
}

static void draw_menu(const Game *g, const Menu *m)
{
    DrawText(m->title, MAP_PX / 2 - MeasureText(m->title, 80) / 2, 110, 80, RAYWHITE);
    if (m->subtitle) DrawText(m->subtitle, MAP_PX / 2 - MeasureText(m->subtitle, 20) / 2, 208, 20, LIGHTGRAY);
    for (int i = 0; i < m->n; i++) {
        Rectangle r = button_rect(i);
        int hot = button_hot(m, i);
        const char *label = m->b[i].label ? m->b[i].label : settings_label(&g->settings, m->b[i].setting);
        Color ink = !m->b[i].press ? (Color){ 90, 92, 100, 255 } : hot ? YELLOW : RAYWHITE;
        DrawRectangleRec(r, hot ? (Color){ 52, 56, 68, 255 } : (Color){ 36, 39, 48, 255 });
        DrawRectangleLinesEx(r, 2, ink);
        DrawText(label, (int)(r.x + r.width / 2) - MeasureText(label, 30) / 2,
                 (int)r.y + 15, 30, ink);
    }
}

static void draw_place(const Game *g)
{
    draw_lobby(g);
    int tx, ty;
    if (!mouse_tile(&tx, &ty)) return;
    Lobby trial = g->lobby;                        /* what a click would do, on a copy */
    Placement p = selected_at(g, tx, ty);
    int ok = lobby_place(&trial, p);
    int size = UNIT_DEFS[p.type].size;
    DrawRectangleLines(p.x * TILE, (p.y - size + 1) * TILE, size * TILE, size * TILE, ok ? WHITE : (Color){ 255, 80, 80, 255 });
    if (ok) draw_placement(p);
}

static void draw_type_code(const Game *g)
{
    draw_lobby(g);
    const Input *in = &g->input;
    char grouped[sizeof in->text * 2];
    DrawRectangle(0, MAP_PY / 2 - 60, MAP_PX, 120, (Color){ 0, 0, 0, 220 });
    DrawText("Type the opponent's army code   (ENTER = load, ESC = cancel, Ctrl+V = paste)",
             20, MAP_PY / 2 - 50, 18, RAYWHITE);
    DrawText(TextFormat("%s%s", group4(in->text, grouped, sizeof grouped),
             ((int)(GetTime() * 2) & 1) ? "_" : " "), 20, MAP_PY / 2 - 12, 20, (Color){ 255, 230, 140, 255 });
    Lobby trial = g->lobby;                        /* what ENTER would do, on a copy */
    const char *err = in->len ? lobby_import(&trial, in->text) : "waiting for input";
    DrawText(err ? err : "looks valid - press ENTER", 20, MAP_PY / 2 + 28, 16, err ? LIGHTGRAY : GOOD_C);
}

static void draw_fight(const Game *g)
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
        [SEAT_MIRROR] = "mirror match: same army on both sides",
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
        Color c = s->outcome == OUTCOME_DRAW ? RAYWHITE : s->outcome == OUTCOME_RED_WINS ? RED_C : BLUE_C;
        int w = MeasureText(txt, 64);
        DrawRectangle(MAP_PX / 2 - w / 2 - 20, MAP_PY / 2 - 44, w + 40, 88, (Color){ 0, 0, 0, 190 });
        DrawText(txt, MAP_PX / 2 - w / 2, MAP_PY / 2 - 32, 64, c);
    }
}

/* ---- input -------------------------------------------------------------- */
static void update_menu(Game *g, const Menu *m)
{
    for (int i = 0; i < m->n; i++)
        if (button_pressed(m, i)) { m->b[i].press(g, &m->b[i]); return; }
}

static void update_place(Game *g)
{
    Lobby *l = &g->lobby;
    if (ctrl_down()) {
        if (IsKeyPressed(KEY_C)) copy_my_code(g);
        if (IsKeyPressed(KEY_V)) paste_code(g);
    } else {
        for (UnitType t = 0; t < U_TYPES; t++) if (IsKeyPressed(KEY_ONE + t)) select_unit(g, t);
        if (IsKeyPressed(KEY_C)) { lobby_clear(l); say(g, "Cleared."); }
        if (IsKeyPressed(KEY_R)) random_opponent(g);
        if (IsKeyPressed(KEY_M)) {
            int lost = lobby_set_map(l, (l->rules.mapid + 1) % NUM_MAPS);
            say(g, "Now on map %s.%s Trade army codes on this map.", MAP_NAMES[l->rules.mapid],
                lost ? TextFormat(" %d of your units did not fit.", lost) : "");
        }
        if (IsKeyPressed(KEY_H)) {
            g->mode = MODE_TYPE_CODE; g->input = (Input){ 0 };
            while (GetCharPressed() > 0) {}                /* don't type the 'h' */
            return;
        }
        if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER)) {
            start_fight(g, g->settings.v[SET_FIGHT_SPEED]);
            return;
        }
        if (IsKeyPressed(KEY_ESCAPE)) { g->mode = MODE_MENU; return; }
    }

    int tx, ty;
    if (!mouse_tile(&tx, &ty)) return;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && lobby_place(l, selected_at(g, tx, ty)))
        g->status[0] = 0;
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) lobby_remove_at(l, tx, ty);
}

static void update_type_code(Game *g)
{
    Input *in = &g->input;
    int c;
    while ((c = GetCharPressed()) > 0) input_append(in, (char)c);
    if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && in->len > 0)
        in->text[--in->len] = 0;
    if (ctrl_down() && IsKeyPressed(KEY_V)) {
        const char *clip = GetClipboardText();
        *in = (Input){ 0 };
        for (; clip && *clip; clip++) input_append(in, *clip);
    }
    if (IsKeyPressed(KEY_ESCAPE)) g->mode = MODE_PLACE;
    if ((IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) && import_text(g, in->text))
        g->mode = MODE_PLACE;
}

static void update_fight(Game *g)
{
    if (IsKeyPressed(KEY_ESCAPE)) { g->mode = MODE_PLACE; return; }
    if (IsKeyPressed(KEY_R)) { start_fight(g, g->fight.speed_shift); return; }
    Fight *f = &g->fight;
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

/* the modes that are not menus; main() checks that every mode is one or the other */
static const struct { void (*update)(Game *); void (*draw)(const Game *); } MODES[MODE_COUNT] = {
    [MODE_PLACE]     = { update_place,     draw_place     },
    [MODE_TYPE_CODE] = { update_type_code, draw_type_code },
    [MODE_FIGHT]     = { update_fight,     draw_fight     },
};

static void update_mode(Game *g)
{
    if (MENU_OF[g->mode]) update_menu(g, MENU_OF[g->mode]);
    else MODES[g->mode].update(g);
}

static void draw_mode(const Game *g)
{
    if (MENU_OF[g->mode]) draw_menu(g, MENU_OF[g->mode]);
    else MODES[g->mode].draw(g);
}

/* ---- window ------------------------------------------------------------- */
/* The game is laid out for MAP_PX x WIN_H; fullscreen scales that up and
 * centres it. Returns the camera to draw with and maps the mouse back. */
static Camera2D fit_window(int fullscreen)
{
    if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) != fullscreen) ToggleBorderlessWindowed();
    float w = (float)GetScreenWidth(), h = (float)GetScreenHeight();
    float zoom = w / MAP_PX < h / WIN_H ? w / MAP_PX : h / WIN_H;
    Vector2 offset = { (w - MAP_PX * zoom) / 2, (h - WIN_H * zoom) / 2 };
    SetMouseOffset((int)-offset.x, (int)-offset.y);
    SetMouseScale(1 / zoom, 1 / zoom);
    return (Camera2D){ .offset = offset, .zoom = zoom };
}

int main(int argc, char **argv)
{
    static Game g;
    for (int m = 0; m < MODE_COUNT; m++) assert(MENU_OF[m] || (MODES[m].update && MODES[m].draw));
    g.rng = (uint32_t)time(NULL);
    g.mode = MODE_MENU;
    g.sel = U_CIRCLE;
    g.sel_goal = UNIT_DEFS[U_CIRCLE].goal;
    lobby_init(&g.lobby, (Rules){ 0, MULTIPLAYER_BUDGET });
    say(&g, "Place shapes on your half, then trade army codes with a friend.");
    if (argc > 1 && import_text(&g, argv[1]))       /* ./shapewar <opponent code> */
        g.mode = MODE_PLACE;

    InitWindow(MAP_PX, WIN_H, "Shapewar prototype");
    SetExitKey(KEY_NULL);                            /* ESC = back, not quit */
    SetTargetFPS(60);
    set_glyph(GetFontDefault(), 'S', GLYPH_S);
    snprintf(g.settings_path, sizeof g.settings_path, "%sshapewar.cfg", GetApplicationDirectory());
    settings_load(&g.settings, g.settings_path);

    while (!g.quit && !WindowShouldClose()) {
        Camera2D view = fit_window(g.settings.v[SET_FULLSCREEN] == FULLSCREEN_ON);
        update_mode(&g);
        BeginDrawing();
        ClearBackground((Color){ 24, 26, 32, 255 });
        BeginMode2D(view);
        draw_mode(&g);
        EndMode2D();
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
