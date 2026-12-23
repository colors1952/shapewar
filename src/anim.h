/*
 * anim.h - how units move and what flies around them in a fight. Everything here
 * is a pure function of time; fight.c keeps track of when things happened.
 */
#ifndef ANIM_H
#define ANIM_H
#include "draw.h"

#define DROP_S 0.55f               /* seconds drop_in takes */

typedef struct {                   /* how a body differs from standing still */
    float fwd, side, lift;         /* pixels: the way it faces, to its right, up the screen */
    float len, wid;                /* scale along and across the way it faces */
    float turn;                    /* degrees */
} Pose;

typedef struct { float since, until; } Attack;   /* seconds since a unit's last attack, and to its next */

Pose pose_add(Pose a, Pose b);
void draw_posed(UnitType type, Goal goal, Color col, float angle, Vector2 at, Pose p);

Pose attack_pose(UnitType type, Attack a);
void draw_afterimages(UnitType type, Goal goal, Color col, float angle, Vector2 at, Attack a);   /* goes under the unit */
Pose flinch(float t);                       /* t: seconds since it was hurt */
Pose waddle(float walked, float gait);      /* pixels walked; gait 0 = stands, 1 = walks */
Pose drop_in(float t);                      /* t: seconds since it began to fall */
Pose cheer(float t);

void draw_streak(Vector2 from, Vector2 tip);             /* an arrow fired at `from` */
void draw_boulder(Vector2 from, Vector2 to, float p);    /* p: 0 = thrown, 1 = lands */
/* t: seconds since the boulder landed; every seed gives another crater */
void draw_landing(Vector2 c, float splash, float t);
void draw_crater(Vector2 c, float splash, int seed, float t);
Vector2 landing_shake(float t);

void draw_sparks(Vector2 c, float angle, float t);       /* flying off the way `angle` points */
void draw_damage(Vector2 c, int dmg, int seed, float t); /* the seed spreads numbers that come together */

#endif
