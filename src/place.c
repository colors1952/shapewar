/* place.c - the placement screen, and typing an opponent's code on top of it. */
#include "board.h"

static const Color MINE_C  = { 236, 196, 70, 255 };   /* your army before a side is decided */
static const Color GOOD_C  = { 140, 230, 140, 255 };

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
int import_text(Game *g, const char *text)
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

static void fight_opponent(Game *g)
{
    Sim start;
    Seat seat;
    const char *err = lobby_start(&g->lobby, &start, &seat);
    if (err) say(g, "Can't fight yet: %s. (Ctrl+V or H loads an army code, R a random opponent.)", err);
    else start_fight(g, &start, seat);
}

static void input_append(Input *in, char c)
{
    if (c > 32 && c < 127 && in->len < (int)sizeof in->text - 1) {
        in->text[in->len++] = c;
        in->text[in->len] = 0;
    }
}

/* ---- drawing ------------------------------------------------------------ */
/* the map, your army and the HUD: what both lobby modes show */
static void draw_lobby(const Game *g)
{
    const Lobby *l = &g->lobby;
    draw_map(map_get(l->rules.mapid));
    /* you always place on the left half; shade the other one */
    DrawRectangle(HALF_W * TILE, 0, HALF_W * TILE, MAP_PY, (Color){ 0, 0, 0, 120 });
    DrawRectangle(MAP_PX / 2 - 1, 0, 2, MAP_PY, WHITE);
    for (int i = 0; i < l->mine.n; i++) draw_placement(l->mine.p[i], TEAM_RED, MINE_C);

    int y = MAP_PY + 6;
    DrawText(TextFormat("PLACEMENT  map: %s   budget: %d/%d", MAP_NAMES[l->rules.mapid],
             army_cost(&l->mine), l->rules.budget), 8, y, 18, RAYWHITE);
    if (l->opp.n)
        DrawText(TextFormat("opponent loaded: %d units", l->opp.n), MAP_PX - 190, y + 2, 14, NOTE_C);
    y += 24;
    draw_picker(g, y);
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

void draw_place(const Game *g)
{
    draw_lobby(g);
    int tx, ty;
    if (mouse_tile(&tx, &ty))
        draw_preview(&g->lobby.rules, &g->lobby.mine, selected_at(g, tx, ty), TEAM_RED, MINE_C);
}

void draw_type_code(const Game *g)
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

/* ---- input -------------------------------------------------------------- */
void update_place(Game *g)
{
    Lobby *l = &g->lobby;
    if (ctrl_down()) {
        if (IsKeyPressed(KEY_C)) copy_my_code(g);
        if (IsKeyPressed(KEY_V)) paste_code(g);
    } else {
        update_picker(g);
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
            fight_opponent(g);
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

void update_type_code(Game *g)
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
