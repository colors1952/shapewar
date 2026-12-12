/*
 * main.c - 2D top-down front end (raylib): the start menu, then maps input to
 * Lobby actions and draws the Lobby / Sim; all game rules live in lobby.c, world.c and sim.c.
 * A 3D view later = replace the draw_* functions with Camera3D + DrawCube /
 * DrawSphere / DrawModel calls that use the same unit positions (x/FIX, y/FIX)
 * plus a height. Nothing in the core needs to change.
 */
#include "raylib.h"
#include "sim.h"
#include "armycode.h"
#include "lobby.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define TILE   24
#define MAP_PX (MAP_W * TILE)
#define MAP_PY (MAP_H * TILE)
#define HUD_H  132
#define MAX_SPEED_SHIFT 4          /* fight speed = 1 << shift: x1 .. x16 */
#define REPO_URL "github.com/colors1952/shapewar"

typedef enum {
    MODE_MENU, MODE_INFO, MODE_QUIT, MODE_PLACE, MODE_TYPE_CODE, MODE_FIGHT, MODE_COUNT
} Mode;

typedef struct {                   /* MODE_FIGHT */
    Sim   sim;
    Seat  seat;
    int   speed_shift, paused;
    float acc;                     /* ticks owed to the sim */
} Fight;

typedef struct {                   /* MODE_TYPE_CODE text field */
    char text[200];
    int  len;
} Input;

typedef struct {
    Mode     mode;
    Lobby    lobby;
    UnitType sel;                  /* unit type to place */
    Fight    fight;
    Input    input;
    char     status[200];
    uint32_t rng;
    int      quit;                 /* the main loop stops after this frame */
} Game;

typedef struct {
    const char *label;
    void (*press)(Game *);         /* NULL = not built yet: drawn dimmed, can't be clicked */
    KeyboardKey key;               /* also pressed by this key; KEY_NULL = mouse only */
} Button;

typedef struct {                   /* MODE_MENU, MODE_INFO, MODE_QUIT: a title over a column of buttons */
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

/* ---- actions ------------------------------------------------------------ */
static int import_text(Game *g, const char *text)
{
    const char *err = lobby_import(&g->lobby, text);
    if (err) { say(g, "Opponent's army code rejected: %s.", err); return 0; }
    say(g, "Opponent loaded on map %s. Press SPACE to fight.", MAP_NAMES[g->lobby.mapid]);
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

static void start_fight(Game *g)
{
    Fight f = { 0 };
    const char *err = lobby_start(&g->lobby, &f.sim, &f.seat);
    if (err) { say(g, "Can't fight yet: %s. (Ctrl+V or H loads an army code, R a random opponent.)", err); return; }
    g->fight = f;
    g->mode = MODE_FIGHT;
}

static void go_place(Game *g) { g->mode = MODE_PLACE; }
static void go_info(Game *g)  { g->mode = MODE_INFO; }
static void go_menu(Game *g)  { g->mode = MODE_MENU; }
static void go_quit(Game *g)  { g->mode = MODE_QUIT; }
static void quit_game(Game *g) { g->quit = 1; }
static void open_repo(Game *g) { (void)g; OpenURL("https://" REPO_URL); }

static const Button MAIN_BUTTONS[] = {
    { "MULTIPLAYER", go_place, KEY_NULL }, { "SINGLEPLAYER", NULL, KEY_NULL },
    { "SETTINGS", NULL, KEY_NULL }, { "INFO", go_info, KEY_NULL }, { "QUIT [ESC]", go_quit, KEY_ESCAPE },
};
static const Button INFO_BUTTONS[] = { { REPO_URL, open_repo, KEY_NULL }, { "BACK [ESC]", go_menu, KEY_ESCAPE } };
static const Button QUIT_BUTTONS[] = { { "YES [ENTER]", quit_game, KEY_ENTER }, { "NO [ESC]", go_menu, KEY_ESCAPE } };

static const Menu *const MENU_OF[] = {
    [MODE_MENU] = &(Menu){ "SHAPEWAR", NULL, MAIN_BUTTONS, sizeof MAIN_BUTTONS / sizeof MAIN_BUTTONS[0] },
    [MODE_INFO] = &(Menu){ "INFO",
        "Shapewar is free and open source software. Get the source code here:",
        INFO_BUTTONS, sizeof INFO_BUTTONS / sizeof INFO_BUTTONS[0] },
    [MODE_QUIT] = &(Menu){ "QUIT?",    NULL, QUIT_BUTTONS, sizeof QUIT_BUTTONS / sizeof QUIT_BUTTONS[0] },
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

/* One body drawer per unit type, centred on c; angle 0 = facing +x. */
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
    (void)angle;
    DrawRectangle((int)c.x - 10, (int)c.y - 10, 20, 20, col);
    DrawRectangleLines((int)c.x - 10, (int)c.y - 10, 20, 20, edge);
}

static const DrawBody DRAW_BODY[] = {
    [U_CIRCLE] = body_circle, [U_TRIANGLE] = body_triangle, [U_SQUARE] = body_square,
};
_Static_assert(sizeof DRAW_BODY / sizeof DRAW_BODY[0] == U_TYPES, "every unit type needs a DRAW_BODY entry");

/* Bodies point along x * face (+1 / -1). */
static void draw_shape(UnitType type, Color col, int face, float cx, float cy)
{
    DRAW_BODY[type]((Vector2){ cx, cy }, face > 0 ? 0.0f : 180.0f, col, (Color){ 15, 15, 20, 255 });
}

/* only damaged units get a bar */
static void draw_hp_bar(float cx, float cy, float hpfrac)
{
    if (hpfrac >= 1.0f) return;
    DrawRectangle((int)cx - 10, (int)cy - 17, 20, 3, (Color){ 30, 30, 30, 220 });
    DrawRectangle((int)cx - 10, (int)cy - 17, (int)(20 * hpfrac), 3, (Color){ 90, 230, 90, 255 });
}

static void draw_tile_shape(UnitType type, int tx, int ty)
{
    draw_shape(type, MINE_C, facing(TEAM_RED), tx * TILE + TILE / 2.0f, ty * TILE + TILE / 2.0f);
}

/* the map, your army and the HUD: what both lobby modes show */
static void draw_lobby(const Game *g)
{
    const Lobby *l = &g->lobby;
    draw_map(map_get(l->mapid));
    /* you always place on the left half; shade the other one */
    DrawRectangle(HALF_W * TILE, 0, HALF_W * TILE, MAP_PY, (Color){ 0, 0, 0, 120 });
    DrawRectangle(MAP_PX / 2 - 1, 0, 2, MAP_PY, WHITE);
    for (int i = 0; i < l->mine.n; i++) draw_tile_shape(l->mine.p[i].type, l->mine.p[i].x, l->mine.p[i].y);

    int y = MAP_PY + 6;
    DrawText(TextFormat("PLACEMENT  map: %s   budget: %d/%d", MAP_NAMES[l->mapid],
             army_cost(&l->mine), BUDGET), 8, y, 18, RAYWHITE);
    if (l->opp.n)
        DrawText(TextFormat("opponent loaded: %d units", l->opp.n), MAP_PX - 190, y + 2, 14, NOTE_C);
    y += 24;
    for (UnitType t = 0; t < U_TYPES; t++) {
        const UnitDef *d = &UNIT_DEFS[t];
        DrawText(TextFormat("[%d] %s cost %d  hp %d dmg %d %s", t + 1, d->name, d->cost, d->hp,
                 d->dmg, d->proj_speed ? "ranged" : "melee"), 8 + t * (MAP_PX / U_TYPES), y, 14,
                 t == g->sel ? YELLOW : LIGHTGRAY);
    }
    y += 20;
    DrawText("LMB place  RMB remove  C clear  M next map  R random opponent   ESC menu", 8, y, 14, LIGHTGRAY);
    y += 18;
    DrawText("H type OPPONENT code   Ctrl+C copy yours   Ctrl+V paste theirs   SPACE fight", 8, y, 14, LIGHTGRAY);
    y += 22;
    char h[CODE_BUF], grouped[CODE_BUF * 2];
    const char *shown = lobby_code(l, h) ? group4(h, grouped, sizeof grouped) : "(place some shapes)";
    DrawText(TextFormat("your army code: %s", shown), 8, y, 20, GOOD_C);
    y += 22;
    DrawText(g->status, 8, y, 14, NOTE_C);
}

static void draw_menu(const Game *g)
{
    const Menu *m = MENU_OF[g->mode];
    DrawText(m->title, MAP_PX / 2 - MeasureText(m->title, 80) / 2, 110, 80, RAYWHITE);
    if (m->subtitle) DrawText(m->subtitle, MAP_PX / 2 - MeasureText(m->subtitle, 20) / 2, 208, 20, LIGHTGRAY);
    for (int i = 0; i < m->n; i++) {
        Rectangle r = button_rect(i);
        int hot = button_hot(m, i);
        Color ink = !m->b[i].press ? (Color){ 90, 92, 100, 255 } : hot ? YELLOW : RAYWHITE;
        DrawRectangleRec(r, hot ? (Color){ 52, 56, 68, 255 } : (Color){ 36, 39, 48, 255 });
        DrawRectangleLinesEx(r, 2, ink);
        DrawText(m->b[i].label, (int)(r.x + r.width / 2) - MeasureText(m->b[i].label, 30) / 2,
                 (int)r.y + 15, 30, ink);
    }
}

static void draw_place(const Game *g)
{
    draw_lobby(g);
    int tx, ty;
    if (!mouse_tile(&tx, &ty)) return;
    Lobby trial = g->lobby;                        /* what a click would do, on a copy */
    int ok = lobby_place(&trial, (Placement){ g->sel, (uint8_t)tx, (uint8_t)ty });
    DrawRectangleLines(tx * TILE, ty * TILE, TILE, TILE, ok ? WHITE : (Color){ 255, 80, 80, 255 });
    if (ok) draw_tile_shape(g->sel, tx, ty);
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
        float cx = (float)u->x * TILE / FIX, cy = (float)u->y * TILE / FIX;
        draw_shape(u->type, u->team == TEAM_RED ? RED_C : BLUE_C, facing(u->team), cx, cy);
        draw_hp_bar(cx, cy, (float)u->hp / UNIT_DEFS[u->type].hp);
    }
    for (int i = 0; i < MAX_PROJ; i++) {
        const Proj *p = &s->pr[i];
        if (p->alive) DrawCircle((int)((float)p->x * TILE / FIX), (int)((float)p->y * TILE / FIX), 3, YELLOW);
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
    DrawText(TextFormat("sim checksum %08X (should match on both PCs)", sim_checksum(s)), 8, y + 46, 14, LIGHTGRAY);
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
static void update_menu(Game *g)
{
    const Menu *m = MENU_OF[g->mode];
    for (int i = 0; i < m->n; i++)
        if (button_pressed(m, i)) { m->b[i].press(g); return; }
}

static void update_place(Game *g)
{
    Lobby *l = &g->lobby;
    if (ctrl_down()) {
        if (IsKeyPressed(KEY_C)) copy_my_code(g);
        if (IsKeyPressed(KEY_V)) paste_code(g);
    } else {
        for (UnitType t = 0; t < U_TYPES; t++) if (IsKeyPressed(KEY_ONE + t)) g->sel = t;
        if (IsKeyPressed(KEY_C)) { lobby_clear(l); say(g, "Cleared."); }
        if (IsKeyPressed(KEY_R)) random_opponent(g);
        if (IsKeyPressed(KEY_M)) {
            int lost = lobby_set_map(l, (l->mapid + 1) % NUM_MAPS);
            say(g, "Now on map %s.%s Trade army codes on this map.", MAP_NAMES[l->mapid],
                lost ? TextFormat(" %d of your units did not fit.", lost) : "");
        }
        if (IsKeyPressed(KEY_H)) {
            g->mode = MODE_TYPE_CODE; g->input = (Input){ 0 };
            while (GetCharPressed() > 0) {}                /* don't type the 'h' */
            return;
        }
        if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER)) { start_fight(g); return; }
        if (IsKeyPressed(KEY_ESCAPE)) { g->mode = MODE_MENU; return; }
    }

    int tx, ty;
    if (!mouse_tile(&tx, &ty)) return;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
        lobby_place(l, (Placement){ g->sel, (uint8_t)tx, (uint8_t)ty }))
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
    if (IsKeyPressed(KEY_R)) { start_fight(g); return; }
    Fight *f = &g->fight;
    if (IsKeyPressed(KEY_SPACE)) f->paused = !f->paused;
    if (IsKeyPressed(KEY_UP)   && f->speed_shift < MAX_SPEED_SHIFT) f->speed_shift++;
    if (IsKeyPressed(KEY_DOWN) && f->speed_shift > 0)               f->speed_shift--;
    if (f->paused) return;
    f->acc += GetFrameTime() * TICK_HZ * (1 << f->speed_shift);
    int guard = 0;
    while (f->acc >= 1.0f && guard++ < 200) { sim_step(&f->sim); f->acc -= 1.0f; }
    if (f->acc >= 1.0f) f->acc = 0;                 /* too far behind: drop the backlog */
}

static const struct { void (*update)(Game *); void (*draw)(const Game *); } MODES[] = {
    [MODE_MENU]      = { update_menu,      draw_menu      },
    [MODE_INFO]      = { update_menu,      draw_menu      },
    [MODE_QUIT]      = { update_menu,      draw_menu      },
    [MODE_PLACE]     = { update_place,     draw_place     },
    [MODE_TYPE_CODE] = { update_type_code, draw_type_code },
    [MODE_FIGHT]     = { update_fight,     draw_fight     },
};
_Static_assert(sizeof MODES / sizeof MODES[0] == MODE_COUNT, "every mode needs a MODES entry");

int main(int argc, char **argv)
{
    static Game g;
    g.rng = (uint32_t)time(NULL);
    g.mode = MODE_MENU;
    g.sel = U_CIRCLE;
    lobby_init(&g.lobby, 0);
    say(&g, "Place shapes on your half, then trade army codes with a friend.");
    if (argc > 1 && import_text(&g, argv[1]))       /* ./shapewar <opponent code> */
        g.mode = MODE_PLACE;

    InitWindow(MAP_PX, MAP_PY + HUD_H, "Shapewar prototype");
    SetExitKey(KEY_NULL);                            /* ESC = back, not quit */
    SetTargetFPS(60);
    set_glyph(GetFontDefault(), 'S', GLYPH_S);

    while (!g.quit && !WindowShouldClose()) {
        MODES[g.mode].update(&g);
        BeginDrawing();
        ClearBackground((Color){ 24, 26, 32, 255 });
        MODES[g.mode].draw(&g);
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
