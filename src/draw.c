/* draw.c - see draw.h. */
#include "draw.h"
#include <assert.h>
#include <math.h>

float px_of(int32_t p) { return (float)p * TILE / FIX; }

const char *points_text(int n) { return TextFormat("%d point%s", n, n == 1 ? "" : "s"); }

Color team_color(Team team)
{
    return team == TEAM_RED ? (Color){ 232, 74, 74, 255 } : (Color){ 74, 126, 240, 255 };
}

void draw_map(const Map *m)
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

enum { MAX_CORNERS = 6 };

static void draw_outline(const Vector2 *corner, int n, Color edge)
{
    for (int i = 0; i < n; i++) {
        DrawLineEx(corner[i], corner[(i + 1) % n], BIG_PX, edge);
        DrawCircleV(corner[i], BIG_PX / 2.0f, edge);
    }
}

static void draw_regular(int sides, float radius, Vector2 c, float angle, Color col, Color edge)
{
    Vector2 p[MAX_CORNERS];
    assert(sides <= MAX_CORNERS);
    for (int i = 0; i < sides; i++) {
        float dir = (angle + i * 360.0f / sides) * DEG2RAD;
        p[i] = (Vector2){ c.x + cosf(dir) * radius, c.y + sinf(dir) * radius };
    }
    DrawPoly(c, sides, radius, angle, col);
    draw_outline(p, sides, edge);
}

static void body_circle(Vector2 c, float angle, Color col, Color edge)
{
    (void)angle;
    const float RADIUS = 9;
    DrawCircleV(c, RADIUS, col);
    DrawRing(c, RADIUS - BIG_PX / 2.0f, RADIUS + BIG_PX / 2.0f, 0, 360, 40, edge);
}
static void body_triangle(Vector2 c, float angle, Color col, Color edge) { draw_regular(3, 11, c, angle, col, edge); }
static void body_square(Vector2 c, float angle, Color col, Color edge)   { draw_regular(4, 14, c, angle + 45, col, edge); }
static void body_pentagon(Vector2 c, float angle, Color col, Color edge) { draw_regular(5, 22, c, angle, col, edge); }

/* A body with a tip at outline[0], the rest of it in order around the edge, every
 * point in straight view of the tip. */
static void draw_arrowhead(const Vector2 *outline, int n, Vector2 c, float angle, Color col, Color edge)
{
    float cs = cosf(angle * DEG2RAD), sn = sinf(angle * DEG2RAD);
    Vector2 p[MAX_CORNERS];
    assert(n <= MAX_CORNERS);
    for (int i = 0; i < n; i++)
        p[i] = (Vector2){ c.x + outline[i].x * cs - outline[i].y * sn, c.y + outline[i].x * sn + outline[i].y * cs };
    for (int i = 1; i + 1 < n; i++) DrawTriangle(p[0], p[i], p[i + 1], col);   /* counter-clockwise on screen, as raylib needs */
    draw_outline(p, n, edge);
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

void draw_shape(UnitType type, Goal goal, Color col, float angle, float cx, float cy)
{
    DRAW_BODY[type][goal]((Vector2){ cx, cy }, angle, col, (Color){ 15, 15, 20, col.a });
}
