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

Team mouse_half(void) { return GetMousePosition().x < MAP_PX / 2 ? TEAM_RED : TEAM_BLUE; }

int mouse_cell(Team half, int *x, int *y)
{
    Vector2 m = GetMousePosition();
    if (m.x < 0 || m.y < 0 || m.x >= MAP_PX || m.y >= MAP_PY) return 0;
    *x = (int)m.x / TILE; *y = (int)m.y / TILE;
    if (half == TEAM_BLUE) *x = MIRROR_X(*x);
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

static int on_offer(const Rules *r, UnitType t) { return !r->stock || r->stock[t] > 0; }

void update_picker(Game *g, const Rules *r)
{
    for (UnitType t = 0; t < U_TYPES; t++)
        if (on_offer(r, t) && IsKeyPressed(KEY_ONE + t)) select_unit(g, t);
}

Placement selected_at(const Game *g, int tx, int ty)
{
    int size = UNIT_DEFS[g->sel].size;
    if (tx == HALF_W - 1) tx = HALF_W - size;
    if (ty < size - 1) ty = size - 1;
    return (Placement){ (uint8_t)g->sel, (uint8_t)tx, (uint8_t)ty, (uint8_t)g->sel_goal };
}

void click_army(Game *g, const Rules *r, Army *a, Team half)
{
    int x, y;
    if (!mouse_cell(half, &x, &y)) return;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && army_add(r, a, selected_at(g, x, y))) g->status[0] = 0;
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) army_remove_at(a, x, y);
}

static void draw_placement(Placement p, Team half, Color col)
{
    float x = px_of(place_center_x(p));
    draw_shape(p.type, p.goal, col, half == TEAM_RED ? 0 : 180, half == TEAM_RED ? x : MAP_PX - x, px_of(place_center_y(p)));
}

Rectangle placement_rect(Placement p, Team half)
{
    int size = UNIT_DEFS[p.type].size, left = half == TEAM_RED ? p.x : MIRROR_X(p.x + size - 1);
    return (Rectangle){ left * TILE, (p.y - size + 1) * TILE, size * TILE, size * TILE };
}

void draw_middle_line(void) { DrawRectangle(MAP_PX / 2 - BIG_PX / 2, 0, BIG_PX, MAP_PY, WHITE); }

void draw_army(const Army *a, Team half, Color col)
{
    for (int i = 0; i < a->n; i++) draw_placement(a->p[i], half, col);
}

void draw_preview(const Game *g, const Rules *r, const Army *a, Team half, Color col)
{
    int x, y;
    if (!mouse_cell(half, &x, &y)) return;
    Placement p = selected_at(g, x, y);
    Army trial = *a;
    int ok = army_add(r, &trial, p);
    Rectangle box = placement_rect(p, half);
    DrawRectangleLinesEx(box, BIG_PX, ok ? WHITE : (Color){ 255, 80, 80, 255 });
    if (ok) draw_placement(p, half, col);
}

static int units_left(const Rules *r, const Army *a, UnitType t)
{
    int left = r->stock[t];
    for (int i = 0; i < a->n; i++) left -= a->p[i].type == t;
    return left;
}

void draw_picker(const Game *g, const Rules *r, const Army *a, int y)
{
    int x = 8;
    for (UnitType t = 0; t < U_TYPES; t++) {
        const UnitDef *d = &UNIT_DEFS[t];
        if (!on_offer(r, t)) continue;
        const char *label = r->stock ? TextFormat("[%d] %s  %d left", t + 1, d->name, units_left(r, a, t))
                                     : TextFormat("[%d] %s %dpt %dhp %ddmg", t + 1, d->name, d->cost, d->hp, d->dmg);
        DrawText(label, x, y, 14, t == g->sel ? YELLOW : LIGHTGRAY);
        x += MeasureText(label, 14) + 14;
    }
}
