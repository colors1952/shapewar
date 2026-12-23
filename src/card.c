/* card.c - see card.h. */
#include "card.h"
#include "sim.h"
#include <math.h>
#include <stdio.h>

enum { STAT_HP, STAT_DMG, STAT_ATTACKS, STAT_RANGE, STAT_SPEED, STAT_COUNT };
static const struct { const char *label, *unit; } STATS[STAT_COUNT] = {
    [STAT_HP] = { "Health", "" }, [STAT_DMG] = { "Damage", "" }, [STAT_ATTACKS] = { "Attacks", " per second" },
    [STAT_RANGE] = { "Range", " tiles" }, [STAT_SPEED] = { "Speed", " tiles per second" },
};

typedef struct { char label[72], value[32], change[32]; int worse; } Line;
typedef struct { const char *name; Line line[STAT_COUNT + 3]; int n; } Card;

static float stat_of(const UnitDef *d, int stat)
{
    switch (stat) {
    case STAT_HP:      return (float)d->hp;
    case STAT_DMG:     return (float)d->dmg;
    case STAT_ATTACKS: return (float)TICK_HZ / d->cooldown;
    case STAT_RANGE:   return (float)d->range / FIX;
    default:           return (float)d->speed * TICK_HZ / FIX;
    }
}

/* one decimal, unless it is .0 */
static const char *number(float v) { return TextFormat("%.*f", fabsf(v - roundf(v)) < 0.05f ? 0 : 1, v); }

static void draw_card(const Card *c, Rectangle beside)
{
    enum { PAD = 10, TITLE = 20, TEXT = 16, ROW = 22, VALUE_X = 80, GAP = 8 };
    const char *title = TextToUpper(c->name);
    int w = MeasureText(title, TITLE);
    for (int i = 0; i < c->n; i++) {
        const Line *l = &c->line[i];
        int right = l->value[0] ? VALUE_X + MeasureText(l->value, TEXT) + GAP + MeasureText(l->change, TEXT)
                                : MeasureText(l->label, TEXT);
        if (right > w) w = right;
    }
    w += 2 * PAD;
    int h = 2 * PAD + ROW + 6 + c->n * ROW;
    int x = (int)(beside.x + beside.width) + GAP, y = (int)beside.y;
    if (x + w > MAP_PX) x = (int)beside.x - GAP - w;
    if (y + h > WIN_H) y = WIN_H - h;

    DrawRectangle(x, y, w, h, (Color){ 16, 17, 22, 240 });
    DrawRectangleLines(x, y, w, h, LIGHTGRAY);
    x += PAD; y += PAD;
    DrawText(title, x, y, TITLE, RAYWHITE);
    y += ROW + 6;
    for (int i = 0; i < c->n; i++, y += ROW) {
        const Line *l = &c->line[i];
        DrawText(l->label, x, y, TEXT, LIGHTGRAY);
        DrawText(l->value, x + VALUE_X, y, TEXT, RAYWHITE);
        DrawText(l->change, x + VALUE_X + MeasureText(l->value, TEXT) + GAP, y, TEXT, l->worse ? BAD_C : GOOD_C);
    }
}

void draw_unit_card(const UnitDef *normal, const UnitDef *now, Rectangle beside)
{
    Card c = { .name = now->name, .n = STAT_COUNT };
    for (int i = 0; i < STAT_COUNT; i++) {
        Line *l = &c.line[i];
        float v = stat_of(now, i), more = v - stat_of(normal, i);
        snprintf(l->label, sizeof l->label, "%s", STATS[i].label);
        snprintf(l->value, sizeof l->value, "%s%s", number(v), STATS[i].unit);
        l->worse = more < 0;
        if (more != 0) snprintf(l->change, sizeof l->change, "(%s%s)", more > 0 ? "+" : "", number(more));
    }
    draw_card(&c, beside);
}

/* One line each for the first unit type it kills in a different number of hits, and
 * the first that needs a different number to kill it. More damage or health that
 * changes neither gets a line saying so. */
static void add_hits(Card *c, const UnitDef *without, const UnitDef *with)
{
    if (without->dmg == with->dmg && without->hp == with->hp) return;
    const int stats = c->n;
    for (int t = 0; t < U_TYPES; t++) {
        int before = hits_to_kill(without, &UNIT_DEFS[t]), after = hits_to_kill(with, &UNIT_DEFS[t]);
        if (before == after) continue;
        snprintf(c->line[c->n++].label, sizeof c->line[0].label, "Kills a %s in %d hits instead of %d.",
                 TextToLower(UNIT_DEFS[t].name), after, before);
        break;
    }
    for (int t = 0; t < U_TYPES; t++) {
        int before = hits_to_kill(&UNIT_DEFS[t], without), after = hits_to_kill(&UNIT_DEFS[t], with);
        if (before == after) continue;
        snprintf(c->line[c->n++].label, sizeof c->line[0].label, "Dies to a %s in %d hits instead of %d.",
                 TextToLower(UNIT_DEFS[t].name), after, before);
        break;
    }
    if (c->n == stats)
        snprintf(c->line[c->n++].label, sizeof c->line[0].label, "Every fight still takes as many hits as before.");
}

void draw_upgrade_card(const UnitDef *without, const UnitDef *with, int limit_without, int limit_with,
                       Rectangle beside)
{
    Card c = { .name = with->name, .n = STAT_COUNT };
    for (int i = 0; i < STAT_COUNT; i++) {
        Line *l = &c.line[i];
        float before = stat_of(without, i), after = stat_of(with, i);
        int same = before == after;
        l->worse = after < before;
        snprintf(l->label, sizeof l->label, "%s", STATS[i].label);
        snprintf(l->value, sizeof l->value, "%s%s", number(before), same ? STATS[i].unit : "");
        if (!same) snprintf(l->change, sizeof l->change, "-> %s%s", number(after), STATS[i].unit);
    }
    if (limit_without != limit_with) {
        Line *l = &c.line[c.n++];
        snprintf(l->label, sizeof l->label, "Limit");
        snprintf(l->value, sizeof l->value, "%d", limit_without);
        snprintf(l->change, sizeof l->change, "-> %d", limit_with);
    }
    add_hits(&c, without, with);
    draw_card(&c, beside);
}
