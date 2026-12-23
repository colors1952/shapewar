/*
 * draw.h - the window layout, and drawing what several screens show: the map and
 * the units on it.
 */
#ifndef DRAW_H
#define DRAW_H
#include "raylib.h"
#include "world.h"

#define TILE   24
#define MAP_PX (MAP_W * TILE)
#define MAP_PY (MAP_H * TILE)
#define HUD_H  132
#define WIN_H  (MAP_PY + HUD_H)
#define BIG_PX 2                 /* a pixel of the pixelated graphics, which is also as wide as outlines are */
#define NOTE_C ((Color){ 255, 210, 120, 255 })   /* the status line */
#define GOOD_C ((Color){ 140, 230, 140, 255 })
#define BAD_C  ((Color){ 240, 130, 110, 255 })

float px_of(int32_t p);        /* sub-units -> pixels */
const char *points_text(int n);   /* "1 point", "2 points" */
Color team_color(Team team);
void  draw_map(const Map *m);
/* a unit's body, centred on (cx,cy); angle in degrees, 0 = facing +x */
void  draw_shape(UnitType type, Goal goal, Color col, float angle, float cx, float cy);

#endif
