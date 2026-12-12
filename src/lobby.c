#include "lobby.h"
#include <stdio.h>
#include <string.h>

void lobby_init(Lobby *l, int mapid)
{
    memset(l, 0, sizeof *l);
    l->mapid = mapid;
}

int lobby_set_map(Lobby *l, int mapid)
{
    Army keep = { .n = 0 };
    for (int i = 0; i < l->mine.n; i++) army_add(map_get(mapid), &keep, l->mine.p[i]);
    int dropped = l->mine.n - keep.n;
    l->mapid = mapid;
    l->mine = keep;
    l->opp.n = 0;
    return dropped;
}

int  lobby_place(Lobby *l, Placement p)  { return army_add(map_get(l->mapid), &l->mine, p); }
void lobby_remove_at(Lobby *l, int x, int y) { army_remove_at(&l->mine, x, y); }
void lobby_clear(Lobby *l)               { l->mine.n = 0; }

static int code_of(const Lobby *l, const Army *a, char out[CODE_BUF])
{
    return a->n ? army_encode(a, l->mapid, out, CODE_BUF) : 0;
}

int lobby_code(const Lobby *l, char out[CODE_BUF])     { return code_of(l, &l->mine, out); }
int lobby_opp_code(const Lobby *l, char out[CODE_BUF]) { return code_of(l, &l->opp, out); }

const char *lobby_import(Lobby *l, const char *code)
{
    static char msg[96];
    int mapid; Army a;
    const char *err = army_import(code, &mapid, &a);
    if (err) return err;
    if (mapid != l->mapid && l->mine.n) {
        snprintf(msg, sizeof msg, "their army is for map %s and you are on %s",
                 MAP_NAMES[mapid], MAP_NAMES[l->mapid]);
        return msg;
    }
    l->mapid = mapid;
    l->opp = a;
    return NULL;
}

void lobby_random_opponent(Lobby *l, uint32_t *rng)
{
    l->opp = army_random(map_get(l->mapid), rng);
}

const char *lobby_start(const Lobby *l, Sim *s, Seat *seat)
{
    if (!l->opp.n)  return "load an opponent first";
    if (!l->mine.n) return "place at least one shape first";
    int c = army_cmp(&l->mine, &l->opp);
    if (c > 0) { sim_init(s, l->mapid, &l->opp, &l->mine); *seat = SEAT_BLUE; }
    else       { sim_init(s, l->mapid, &l->mine, &l->opp); *seat = c < 0 ? SEAT_RED : SEAT_MIRROR; }
    return NULL;
}

Verdict lobby_verdict(Seat seat, Outcome o)
{
    if (o == OUTCOME_RUNNING) return VERDICT_RUNNING;
    if (o == OUTCOME_DRAW)    return VERDICT_DRAW;
    int red_won = o == OUTCOME_RED_WINS;
    if (seat == SEAT_MIRROR)  return red_won ? VERDICT_RED_WINS : VERDICT_BLUE_WINS;
    return red_won == (seat == SEAT_RED) ? VERDICT_WIN : VERDICT_LOSE;
}
