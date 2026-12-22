/* sandbox.c - the sandbox screen: put any troops on both halves and watch them fight.
 * Clearing, random armies and codes act on the half the mouse is over. */
#include "board.h"

static Team mouse_half(void) { return GetMousePosition().x < MAP_PX / 2 ? TEAM_RED : TEAM_BLUE; }

/* the mouse's tile in the frame of the army on that half; 0 if off the map */
static int mouse_cell(Team half, int *x, int *y)
{
    if (!mouse_tile(x, y)) return 0;
    if (half == TEAM_BLUE) *x = MIRROR_X(*x);
    return 1;
}

static const char *half_name(Team half) { return half == TEAM_RED ? "red" : "blue"; }

static void copy_side(Game *g, Team half)
{
    const Sandbox *b = &g->sandbox;
    char h[CODE_BUF];
    if (!army_encode(&b->side[half], b->rules.mapid, h, sizeof h)) {
        say(g, "Nothing to copy: %s has no units.", half_name(half));
        return;
    }
    SetClipboardText(h);
    say(g, "Copied the %s army's code to the clipboard.", half_name(half));
}

/* The code's map wins unless the other army is standing on this one. */
static void paste_side(Game *g, Team half)
{
    Sandbox *b = &g->sandbox;
    const char *clip = GetClipboardText();
    int mapid;
    Army a;
    const char *err = clip && *clip ? army_import(clip, b->rules.budget, &mapid, &a) : "clipboard is empty";
    if (err) { say(g, "Army code rejected: %s.", err); return; }
    if (mapid != b->rules.mapid && b->side[!half].n) {
        say(g, "That army is for map %s: press M to go there first.", MAP_NAMES[mapid]);
        return;
    }
    b->rules.mapid = mapid;
    b->side[half] = a;
    say(g, "Loaded the %s army.", half_name(half));
}

static void next_map(Game *g)
{
    Sandbox *b = &g->sandbox;
    b->rules.mapid = (b->rules.mapid + 1) % NUM_MAPS;
    int lost = army_refit(&b->rules, &b->side[TEAM_RED]) + army_refit(&b->rules, &b->side[TEAM_BLUE]);
    say(g, "Now on map %s.%s", MAP_NAMES[b->rules.mapid], lost ? TextFormat(" %d units did not fit.", lost) : "");
}

static void fight_sides(Game *g)
{
    const Sandbox *b = &g->sandbox;
    if (!b->side[TEAM_RED].n || !b->side[TEAM_BLUE].n) {
        say(g, "Can't fight yet: place at least one shape on each half first.");
        return;
    }
    Sim start;
    sim_init(&start, b->rules.mapid, &b->side[TEAM_RED], &b->side[TEAM_BLUE]);
    start_fight(g, &start, SEAT_NONE);
}

void update_sandbox(Game *g)
{
    Sandbox *b = &g->sandbox;
    Team half = mouse_half();
    Army *side = &b->side[half];
    if (ctrl_down()) {
        if (IsKeyPressed(KEY_C)) copy_side(g, half);
        if (IsKeyPressed(KEY_V)) paste_side(g, half);
    } else {
        update_picker(g);
        if (IsKeyPressed(KEY_C)) { side->n = 0; say(g, "Cleared %s.", half_name(half)); }
        if (IsKeyPressed(KEY_R)) {
            *side = army_random(&(Rules){ b->rules.mapid, MULTIPLAYER_BUDGET }, &g->rng);
            say(g, "Random %s army of at most %d points.", half_name(half), MULTIPLAYER_BUDGET);
        }
        if (IsKeyPressed(KEY_M)) next_map(g);
        if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER)) { fight_sides(g); return; }
        if (IsKeyPressed(KEY_ESCAPE)) { g->mode = MODE_SINGLEPLAYER; return; }
    }

    int x, y;
    if (!mouse_cell(half, &x, &y)) return;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && army_add(&b->rules, side, selected_at(g, x, y)))
        g->status[0] = 0;
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) army_remove_at(side, x, y);
}

void draw_sandbox(const Game *g)
{
    const Sandbox *b = &g->sandbox;
    draw_map(map_get(b->rules.mapid));
    DrawRectangle(MAP_PX / 2 - 1, 0, 2, MAP_PY, WHITE);
    int y = MAP_PY + 6;
    DrawText(TextFormat("SANDBOX  map: %s", MAP_NAMES[b->rules.mapid]), 8, y, 18, RAYWHITE);
    for (Team t = TEAM_RED; t <= TEAM_BLUE; t++) {
        const Army *a = &b->side[t];
        for (int i = 0; i < a->n; i++) draw_placement(a->p[i], t, team_color(t));
        DrawText(TextFormat("%s: %d points, %d/%d units", half_name(t), army_cost(a), a->n, MAX_PLACED),
                 320 + t * 320, y, 18, team_color(t));
    }
    draw_picker(g, y + 24);
    DrawText("LMB place   RMB remove   M next map   4 again: darts flank/charge   SPACE fight   ESC back",
             8, y + 44, 14, LIGHTGRAY);
    DrawText("On the half under the mouse:   C clear   R random army   Ctrl+C copy its code   Ctrl+V paste a code",
             8, y + 62, 14, LIGHTGRAY);
    DrawText(g->status, 8, y + 106, 14, NOTE_C);

    Team half = mouse_half();
    int tx, ty;
    if (mouse_cell(half, &tx, &ty))
        draw_preview(&b->rules, &b->side[half], selected_at(g, tx, ty), half, team_color(half));
}
