/* levels.c - playing a campaign level: placing your army against the level's, and what
 * the fight paid. You are always red, on the left. */
#include "board.h"
#include "card.h"
#include <stdio.h>

/* ---- placing ------------------------------------------------------------ */
void open_level(Game *g, int level)
{
    g->campaign.level = level;
    g->sel = U_CIRCLE;             /* the one type everybody owns */
    g->sel_goal = UNIT_DEFS[U_CIRCLE].goal;
    g->mode = MODE_LEVEL;
    say(g, "Place your shapes on the left half, then press SPACE to fight.");
}

static void fight_level(Game *g)
{
    CampaignPlay *p = &g->campaign;
    Sim start;
    const char *err = campaign_start(&p->save, p->level, &p->mine[p->level], &start);
    if (err) { say(g, "Can't fight yet: %s.", err); return; }
    p->result[0] = 0;
    start_fight(g, &start, SEAT_RED);
    g->mode = MODE_LEVEL_FIGHT;
}

void update_level(Game *g)
{
    CampaignPlay *p = &g->campaign;
    Army *mine = &p->mine[p->level];
    const Rules r = campaign_rules(&p->save, p->level);
    update_picker(g, &r);
    if (IsKeyPressed(KEY_C)) { mine->n = 0; say(g, "Cleared."); }
    if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER)) { fight_level(g); return; }
    if (IsKeyPressed(KEY_ESCAPE)) { g->mode = MODE_CAMPAIGN; g->status[0] = 0; return; }
    click_army(g, &r, mine, TEAM_RED);
}

/* the card of the unit under the mouse, yours or the enemy's */
static void draw_hovered(const CampaignPlay *p)
{
    Team half = mouse_half();
    const Army *a = half == TEAM_RED ? &p->mine[p->level] : &LEVELS[p->level].enemy;
    int x, y, i;
    if (!mouse_cell(half, &x, &y) || (i = army_at(a, x, y)) < 0) return;
    UnitDef mine[U_TYPES];
    campaign_stats(&p->save, mine);
    const UnitDef *normal = &UNIT_DEFS[a->p[i].type];
    draw_unit_card(normal, half == TEAM_RED ? &mine[a->p[i].type] : normal, placement_rect(a->p[i], half));
}

void draw_level_board(const Game *g)
{
    const CampaignPlay *p = &g->campaign;
    const Army *mine = &p->mine[p->level];
    const Rules r = campaign_rules(&p->save, p->level);
    draw_map(map_get(r.mapid));
    draw_middle_line();
    draw_army(mine, TEAM_RED, team_color(TEAM_RED));
    draw_army(&LEVELS[p->level].enemy, TEAM_BLUE, team_color(TEAM_BLUE));
    draw_preview(g, &r, mine, TEAM_RED, team_color(TEAM_RED));
}

void draw_level(const Game *g)
{
    const CampaignPlay *p = &g->campaign;
    const Army *mine = &p->mine[p->level], *enemy = &LEVELS[p->level].enemy;
    const Rules r = campaign_rules(&p->save, p->level);
    int y = MAP_PY + 6;
    DrawText(TextFormat("LEVEL %d  map: %s   you: %d units   enemy: %d units", p->level + 1,
             MAP_NAMES[r.mapid], mine->n, enemy->n), 8, y, 18, RAYWHITE);
    draw_picker(g, &r, mine, y + 24);
    DrawText("LMB place   RMB remove   C clear   SPACE fight   ESC back", 8, y + 44, 14, LIGHTGRAY);
    DrawText(g->status, 8, y + 106, 14, NOTE_C);
    draw_hovered(p);
}

/* ---- the fight ---------------------------------------------------------- */
static void count_result(CampaignPlay *p, Verdict v)
{
    int won = v == VERDICT_WIN, paid = won ? campaign_win(&p->save, p->level) : 0;
    int lost = won && !campaign_save(&p->save, p->path);
    snprintf(p->result, sizeof p->result, "You earned %s.%s", points_text(paid), lost ? " COULD NOT SAVE THIS." : "");
}

void update_level_fight(Game *g)
{
    CampaignPlay *p = &g->campaign;
    update_fight(g);
    if (g->mode != MODE_LEVEL_FIGHT) return;
    Verdict v = lobby_verdict(g->fight.seat, g->fight.sim.outcome);
    if (v == VERDICT_RUNNING) return;
    if (!p->result[0]) count_result(p, v);         /* once, however often it is watched again */
    if (!IsKeyPressed(KEY_ENTER)) return;
    g->mode = v == VERDICT_WIN && p->level == LEVEL_COUNT - 1 ? MODE_COMPLETE : MODE_CAMPAIGN;
    g->status[0] = 0;
}

void draw_level_fight(const Game *g)
{
    draw_fight(g);
    if (g->fight.sim.outcome == OUTCOME_RUNNING) return;
    const char *lines[] = { g->campaign.result, "ENTER continue   ESC try again   R watch again" };
    DrawRectangle(MAP_PX / 2 - 300, MAP_PY / 2 + 52, 600, 64, (Color){ 0, 0, 0, 190 });
    for (int i = 0; i < 2; i++)
        DrawText(lines[i], MAP_PX / 2 - MeasureText(lines[i], 18) / 2, MAP_PY / 2 + 60 + i * 26, 18, RAYWHITE);
}
