/* home.c - the campaign's home screen: recruits on the left, the upgrade tree next to
 * them, the levels along the bottom. */
#include "card.h"
#include "game.h"
#include "rlgl.h"
#include <math.h>
#include <string.h>

#define PANEL_W 230
#define STRIP_Y (MAP_PY + 22)
#define STEP_X  90                 /* tree steps (Upgrade.x, y) -> pixels at zoom 1 */
#define STEP_Y  80
#define NODE_W  160
#define NODE_H  56

static const Rectangle TREE = { PANEL_W, 0, MAP_PX - PANEL_W, STRIP_Y };
static const Color PANEL_C = { 30, 32, 40, 255 };
static const Color BOX_C   = { 36, 39, 48, 255 };
static const Color OFF_C   = { 90, 92, 100, 255 };

static int mouse_on(Rectangle r) { return CheckCollisionPointRec(GetMousePosition(), r); }

/* ---- where things are, and which one the mouse is on (-1: none) ---------- */
static Rectangle level_rect(int level) { return (Rectangle){ 8 + level * 62, STRIP_Y + 10, 54, 54 }; }

static int level_hot(const Campaign *c)
{
    for (int l = 0; l < LEVEL_COUNT; l++)
        if (campaign_unlocked(c, l) && mouse_on(level_rect(l))) return l;
    return -1;
}

/* only the unlocked types have a row */
static Rectangle recruit_rect(const Campaign *c, UnitType type)
{
    int row = 0;
    for (UnitType t = 0; t < type; t++) row += campaign_limit(c, t) > 0;
    return (Rectangle){ 8, 90 + row * 58, PANEL_W - 16, 52 };
}

static int recruit_hot(const Campaign *c)
{
    for (UnitType t = 0; t < U_TYPES; t++)
        if (campaign_limit(c, t) && mouse_on(recruit_rect(c, t))) return (int)t;
    return -1;
}

static float tree_zoom(const TreeView *v) { return powf(1.15f, (float)v->notches); }
static Vector2 tree_origin(const TreeView *v)
{
    return (Vector2){ TREE.x + TREE.width / 2 + v->x, TREE.y + TREE.height / 2 + v->y };
}

static Rectangle node_rect(const TreeView *v, UpgradeId id)
{
    float zoom = tree_zoom(v);
    Vector2 o = tree_origin(v);
    return (Rectangle){ o.x + (UPGRADES[id].x * STEP_X - NODE_W / 2) * zoom,
                        o.y + (UPGRADES[id].y * STEP_Y - NODE_H / 2) * zoom, NODE_W * zoom, NODE_H * zoom };
}

static int upgrade_hot(const Campaign *c, const TreeView *v)
{
    if (!mouse_on(TREE)) return -1;
    for (int id = 0; id < UP_COUNT; id++)
        if (campaign_upgrade_visible(c, id) && mouse_on(node_rect(v, id))) return id;
    return -1;
}

/* ---- input -------------------------------------------------------------- */
static float clamp(float v, float lo, float hi) { return fmaxf(lo, fminf(v, hi)); }

/* Drag anywhere but on an upgrade to move, wheel to zoom on the mouse. The tree can't
 * be moved out of view: a visible upgrade's centre always stays EDGE inside it. */
static void move_tree(const Campaign *c, TreeView *v)
{
    enum { MOST_NOTCHES = 5, EDGE = 40 };
    Vector2 m = GetMousePosition();
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && mouse_on(TREE) && upgrade_hot(c, v) < 0) {
        v->dragging = 1;
        v->grab_x = v->x - m.x;
        v->grab_y = v->y - m.y;
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) v->dragging = 0;
    if (v->dragging) { v->x = m.x + v->grab_x; v->y = m.y + v->grab_y; }

    float wheel = GetMouseWheelMove();
    if (wheel != 0 && !v->dragging && mouse_on(TREE)) {
        Vector2 o = tree_origin(v);
        float before = tree_zoom(v);
        v->notches = (int)clamp(v->notches + (wheel > 0 ? 1.0f : -1.0f), -MOST_NOTCHES, MOST_NOTCHES);
        float grown = tree_zoom(v) / before - 1;
        v->x -= (m.x - o.x) * grown;
        v->y -= (m.y - o.y) * grown;
    }

    int left = 0, right = 0, top = 0, bottom = 0;
    for (int id = 0; id < UP_COUNT; id++) {
        if (!campaign_upgrade_visible(c, id)) continue;
        const Upgrade *up = &UPGRADES[id];
        if (up->x < left)   left = up->x;
        if (up->x > right)  right = up->x;
        if (up->y < top)    top = up->y;
        if (up->y > bottom) bottom = up->y;
    }
    float zoom = tree_zoom(v), room_x = TREE.width / 2 - EDGE, room_y = TREE.height / 2 - EDGE;
    v->x = clamp(v->x, -right * STEP_X * zoom - room_x, -left * STEP_X * zoom + room_x);
    v->y = clamp(v->y, -bottom * STEP_Y * zoom - room_y, -top * STEP_Y * zoom + room_y);
}

/* after trying to buy or refund something: refused = why it couldn't, or NULL */
static void after_trade(Game *g, const char *refused)
{
    CampaignPlay *p = &g->campaign;
    if (refused) { say(g, "Not possible: %s.", refused); return; }
    for (int l = 0; l < LEVEL_COUNT; l++) {        /* a refunded unit leaves the armies it was placed in */
        const Rules r = campaign_rules(&p->save, l);
        army_refit(&r, &p->mine[l]);
    }
    say(g, campaign_save(&p->save, p->path) ? "" : "COULD NOT SAVE THIS.");
}

void reset_campaign(Game *g)
{
    CampaignPlay *p = &g->campaign;
    campaign_init(&p->save);
    memset(p->mine, 0, sizeof p->mine);
    p->loaded = LOAD_OK;
    g->mode = MODE_CAMPAIGN;
    say(g, campaign_save(&p->save, p->path) ? "Progress reset." : "COULD NOT SAVE THIS.");
}

void update_campaign(Game *g)
{
    CampaignPlay *p = &g->campaign;
    Campaign *c = &p->save;
    if (IsKeyPressed(KEY_ESCAPE)) { g->mode = MODE_SINGLEPLAYER; return; }
    move_tree(c, &p->tree);

    int buy = IsMouseButtonPressed(MOUSE_BUTTON_LEFT), refund = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    int level = level_hot(c), type = recruit_hot(c), id = upgrade_hot(c, &p->tree);
    if (buy && level >= 0)   open_level(g, level);
    if (buy && type >= 0)    after_trade(g, campaign_recruit(c, type));
    if (refund && type >= 0) after_trade(g, campaign_dismiss(c, type));
    if (buy && id >= 0)      after_trade(g, campaign_buy(c, id));
    if (refund && id >= 0)   after_trade(g, campaign_refund(c, id));
}

/* ---- drawing ------------------------------------------------------------ */
static void draw_node(const Campaign *c, UpgradeId id, int hot)
{
    static const struct { Color fill, edge, ink; } LOOK[UP_STATE_COUNT] = {
        [UP_OWNED]  = { { 44, 92, 52, 255 }, { 140, 230, 140, 255 }, { 245, 245, 245, 255 } },
        [UP_OPEN]   = { { 52, 56, 68, 255 }, { 245, 245, 245, 255 }, { 245, 245, 245, 255 } },
        [UP_COSTLY] = { { 36, 39, 48, 255 }, { 150, 90, 80, 255 },   { 190, 150, 145, 255 } },
        [UP_LOCKED] = { { 28, 30, 36, 255 }, { 60, 62, 70, 255 },    { 90, 92, 100, 255 } },
    };
    const Upgrade *up = &UPGRADES[id];
    UpgradeState state = campaign_upgrade_state(c, id);
    Rectangle r = { up->x * STEP_X - NODE_W / 2, up->y * STEP_Y - NODE_H / 2, NODE_W, NODE_H };
    const char *under = state == UP_OWNED ? "owned" : points_text(up->price);
    DrawRectangleRec(r, LOOK[state].fill);
    DrawRectangleLinesEx(r, 2, hot ? YELLOW : LOOK[state].edge);
    DrawText(up->name, up->x * STEP_X - MeasureText(up->name, 18) / 2, (int)r.y + 9, 18, LOOK[state].ink);
    DrawText(under, up->x * STEP_X - MeasureText(under, 14) / 2, (int)r.y + 33, 14, LOOK[state].ink);
}

static void draw_tree(const Campaign *c, const TreeView *v)
{
    Vector2 o = tree_origin(v);
    float zoom = tree_zoom(v);
    rlPushMatrix();
    rlTranslatef(o.x, o.y, 0);
    rlScalef(zoom, zoom, 1);
    for (int id = 0; id < UP_COUNT; id++) {
        const Upgrade *up = &UPGRADES[id];
        if (up->parent == UP_NONE || !campaign_upgrade_visible(c, id)) continue;
        const Upgrade *from = &UPGRADES[up->parent];
        DrawLineEx((Vector2){ from->x * STEP_X, from->y * STEP_Y }, (Vector2){ up->x * STEP_X, up->y * STEP_Y }, 3,
                   c->owned[up->parent] ? GOOD_C : OFF_C);
    }
    int hot = upgrade_hot(c, v);
    for (int id = 0; id < UP_COUNT; id++)
        if (campaign_upgrade_visible(c, id)) draw_node(c, id, id == hot);
    rlPopMatrix();
}

static void draw_recruits(const Campaign *c)
{
    int hot = recruit_hot(c);
    for (UnitType t = 0; t < U_TYPES; t++) {
        int limit = campaign_limit(c, t);
        if (!limit) continue;
        Rectangle r = recruit_rect(c, t);
        int x = (int)r.x, y = (int)r.y, full = c->units[t] >= limit;
        int costly = campaign_points(c) < UNIT_DEFS[t].cost;
        DrawRectangleRec(r, BOX_C);
        DrawRectangleLinesEx(r, 2, (int)t == hot ? YELLOW : full || costly ? OFF_C : RAYWHITE);
        draw_shape(t, UNIT_DEFS[t].goal, team_color(TEAM_RED), 0, r.x + 26, r.y + 26);
        DrawText(TextFormat("%s  %d/%d", UNIT_DEFS[t].name, c->units[t], limit), x + 52, y + 8, 18, RAYWHITE);
        DrawText(full ? "full" : points_text(UNIT_DEFS[t].cost), x + 52, y + 31, 14, full || costly ? OFF_C : LIGHTGRAY);
    }
}

static void draw_levels(const Campaign *c)
{
    int hot = level_hot(c);
    for (int l = 0; l < LEVEL_COUNT; l++) {
        Rectangle r = level_rect(l);
        Color ink = !campaign_unlocked(c, l) ? OFF_C : l == hot ? YELLOW : c->wins[l] ? GOOD_C : RAYWHITE;
        const char *name = TextFormat("%d", l + 1);
        DrawRectangleRec(r, BOX_C);
        DrawRectangleLinesEx(r, 2, ink);
        DrawText(name, (int)(r.x + r.width / 2) - MeasureText(name, 30) / 2, (int)r.y + 13, 30, ink);
    }
    const char *hint = hot < 0 ? "LMB buy   RMB refund   drag to move   wheel to zoom   ESC back"
                               : TextFormat("Level %d   map: %s   reward: %s", hot + 1, MAP_NAMES[LEVELS[hot].mapid],
                                            points_text(campaign_next_pay(c, hot)));
    DrawText(hint, 8, STRIP_Y + 76, 18, LIGHTGRAY);
}

/* the card of the recruit or upgrade under the mouse */
static void draw_hovered(const Campaign *c, const TreeView *v)
{
    int type = recruit_hot(c), id = upgrade_hot(c, v);
    if (type >= 0) {
        UnitDef stats[U_TYPES];
        campaign_stats(c, stats);
        draw_unit_card(&UNIT_DEFS[type], &stats[type], recruit_rect(c, type));
    }
    if (id >= 0) {
        const UnitType changed = UPGRADES[id].type;
        Campaign without = *c, with = *c;
        UnitDef before[U_TYPES], after[U_TYPES];
        without.owned[id] = 0;
        with.owned[id] = 1;
        campaign_stats(&without, before);
        campaign_stats(&with, after);
        draw_upgrade_card(&before[changed], &after[changed], campaign_limit(&without, changed),
                          campaign_limit(&with, changed), node_rect(v, id));
    }
}

void draw_campaign(const Game *g)
{
    static const char *const LOADED_TXT[LOAD_COUNT] = {
        [LOAD_OK] = "",
        [LOAD_REFUNDED] = "Prices or limits have changed, so everything you had bought was refunded.",
        [LOAD_DAMAGED] = "Your saved campaign was damaged. It was kept as shapewar.sav.damaged and a new one started.",
    };
    const CampaignPlay *p = &g->campaign;
    const Campaign *c = &p->save;
    draw_tree(c, &p->tree);
    DrawText(LOADED_TXT[p->loaded], PANEL_W + 10, 8, 14, NOTE_C);
    DrawText(g->status, PANEL_W + 10, STRIP_Y - 22, 14, NOTE_C);

    DrawRectangle(0, 0, PANEL_W, STRIP_Y, PANEL_C);          /* these cover the tree where it sticks out */
    DrawRectangle(0, STRIP_Y, MAP_PX, WIN_H - STRIP_Y, PANEL_C);
    DrawText("CAMPAIGN", 8, 8, 36, RAYWHITE);
    DrawText(points_text(campaign_points(c)), 8, 52, 24, NOTE_C);
    draw_recruits(c);
    draw_levels(c);
    draw_hovered(c, &p->tree);
}
