/* card.h - the unit card: a unit's stats, shown next to whatever the mouse is on. */
#ifndef CARD_H
#define CARD_H
#include "draw.h"

/* The stats of a unit, and in green how far upgrades moved them from normal. The
 * card stays in the window and off `beside`. */
void draw_unit_card(const UnitDef *normal, const UnitDef *now, Rectangle beside);
/* What an upgrade does to a unit: "8 -> 9", and what that means in hits. */
void draw_upgrade_card(const UnitDef *without, const UnitDef *with, Rectangle beside);

#endif
