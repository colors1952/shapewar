/* board.c - see board.h. */
#include "board.h"
#include <stdarg.h>
#include <stdio.h>

void say(Game *g, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g->status, sizeof g->status, fmt, ap);
    va_end(ap);
}

int ctrl_down(void) { return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL); }

int mouse_tile(int *tx, int *ty)
{
    Vector2 m = GetMousePosition();
    if (m.x < 0 || m.y < 0 || m.x >= MAP_PX || m.y >= MAP_PY) return 0;
    *tx = (int)m.x / TILE; *ty = (int)m.y / TILE;
    return 1;
}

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

void update_picker(Game *g)
{
    for (UnitType t = 0; t < U_TYPES; t++) if (IsKeyPressed(KEY_ONE + t)) select_unit(g, t);
}

Placement selected_at(const Game *g, int tx, int ty)
{
    int size = UNIT_DEFS[g->sel].size;
    if (tx == HALF_W - 1) tx = HALF_W - size;
    if (ty < size - 1) ty = size - 1;
    return (Placement){ (uint8_t)g->sel, (uint8_t)tx, (uint8_t)ty, (uint8_t)g->sel_goal };
}

void draw_placement(Placement p, Team half, Color col)
{
    float x = px_of(place_center_x(p));
    draw_shape(p.type, p.goal, col, half == TEAM_RED ? 0 : 180, half == TEAM_RED ? x : MAP_PX - x, px_of(place_center_y(p)));
}

void draw_preview(const Rules *r, const Army *a, Placement p, Team half, Color col)
{
    Army trial = *a;
    int ok = army_add(r, &trial, p);
    int size = UNIT_DEFS[p.type].size, left = half == TEAM_RED ? p.x : MIRROR_X(p.x + size - 1);
    DrawRectangleLines(left * TILE, (p.y - size + 1) * TILE, size * TILE, size * TILE, ok ? WHITE : (Color){ 255, 80, 80, 255 });
    if (ok) draw_placement(p, half, col);
}

void draw_picker(const Game *g, int y)
{
    int x = 8;
    for (UnitType t = 0; t < U_TYPES; t++) {
        const UnitDef *d = &UNIT_DEFS[t];
        const char *label = TextFormat("[%d] %s %dpt %dhp %ddmg", t + 1, d->name, d->cost, d->hp, d->dmg);
        DrawText(label, x, y, 14, t == g->sel ? YELLOW : LIGHTGRAY);
        x += MeasureText(label, 14) + 14;
    }
}
