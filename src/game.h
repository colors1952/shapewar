/*
 * game.h - the front end's state, and the screens that update and draw it. main.c
 * runs the screen of the current mode; a screen moves on by setting g->mode. A screen
 * with a map draws that and what is on it in its draw_..._board, the rest in its draw_....
 * All game rules live in lobby.c, campaign.c, world.c and sim.c.
 */
#ifndef GAME_H
#define GAME_H
#include "campaign.h"
#include "lobby.h"
#include "settings.h"

typedef enum {
    MODE_MENU, MODE_SINGLEPLAYER, MODE_INFO, MODE_QUIT,
    MODE_SETTINGS, MODE_VIDEO, MODE_INTERFACE, MODE_GAMEPLAY,
    MODE_PLACE, MODE_TYPE_CODE, MODE_SANDBOX, MODE_FIGHT,
    MODE_CAMPAIGN, MODE_LEVEL, MODE_LEVEL_FIGHT, MODE_COMPLETE, MODE_RESET, MODE_COUNT
} Mode;

typedef struct {                   /* how a unit is drawn, beyond what the sim knows */
    float angle;                   /* degrees, 0 = +x, screen y down */
    float hurt;                    /* seconds since it was last hurt */
    float dead;                    /* seconds since it died, 0 while alive */
    float bar;                     /* its share of health, trailing behind the real one */
    float walked;                  /* pixels */
    float gait;                    /* 0 = stands, 1 = walks, easing between them */
    int   attacked;                /* ticks since its last attack */
    int   fighting;                /* a foe is in its reach */
} Look;

typedef struct { float x, y, age; int value, seed; } Mark;   /* pixels, seconds */
enum { MAX_MARKS = 64 };
typedef struct {                   /* things that stay on the map a moment: the newest MAX_MARKS */
    Mark at[MAX_MARKS];
    int  n;                        /* how many there ever were */
} Marks;

typedef struct {                   /* MODE_FIGHT */
    Sim     start, was, sim;       /* as it began, a tick ago, and now */
    Look    look[MAX_UNITS];       /* by unit index, like sim.u */
    int     flown[MAX_PROJ];       /* ticks each shot has flown, by index, like sim.pr */
    Marks   numbers, craters;      /* value: the damage; the splash in sub-units */
    float   opened, over;          /* seconds since the units began to drop in, and since it was decided */
    Seat    seat;
    Mode    from;                  /* the screen to go back to */
    int     speed_shift, paused;
    float   acc;                   /* ticks owed to the sim */
} Fight;

typedef struct {                   /* MODE_TYPE_CODE text field */
    char text[200];
    int  len;
} Input;

typedef struct {                   /* MODE_SANDBOX */
    Rules rules;
    Army  side[2];                 /* by team, each in its own frame */
} Sandbox;

typedef struct {                   /* the upgrade tree on screen; all 0 = centred, normal size */
    float x, y;                    /* pixels moved from the centre */
    int   notches;                 /* of the mouse wheel zoomed in */
    int   dragging;
    float grab_x, grab_y;          /* while dragging: x, y minus the mouse's */
} TreeView;

typedef struct {                   /* the MODE_CAMPAIGN and MODE_LEVEL screens */
    Campaign   save;
    char       path[512];          /* its file */
    LoadResult loaded;             /* how reading that went */
    TreeView   tree;
    int        level;              /* the one being played */
    Army       mine[LEVEL_COUNT];  /* your last army on each level */
    char       result[120];        /* what the current fight paid; empty until it ends */
} CampaignPlay;

typedef struct {
    Mode     mode;
    Lobby    lobby;
    Sandbox  sandbox;
    CampaignPlay campaign;
    UnitType sel;                  /* unit type to place... */
    Goal     sel_goal;             /* ...and its order */
    Fight    fight;
    Input    input;
    Settings settings;
    char     settings_path[512];
    char     status[200];
    uint32_t rng;
    int      quit;                 /* the main loop stops after this frame */
} Game;

/* ---- board.c: the rest of it is in board.h ------------------------------- */
void say(Game *g, const char *fmt, ...);        /* sets the status line under a map you place on */

/* ---- menu.c: every mode that is a title over a column of buttons -------- */
void update_menu(Game *g);
void draw_menu(const Game *g);

/* ---- place.c: placing your army and loading the opponent's -------------- */
int  import_text(Game *g, const char *text);    /* loads an opponent code and says how it went; 1 if loaded */
void update_place(Game *g);
void draw_place_board(const Game *g);
void draw_place(const Game *g);
void update_type_code(Game *g);
void draw_type_code_board(const Game *g);
void draw_type_code(const Game *g);

/* ---- sandbox.c: placing both armies, at any cost ------------------------- */
void update_sandbox(Game *g);
void draw_sandbox_board(const Game *g);
void draw_sandbox(const Game *g);

/* ---- home.c: the campaign's recruits, upgrades and levels ----------------- */
void reset_campaign(Game *g);                   /* a new campaign, saved over the old one, and goes to it */
void update_campaign(Game *g);
void draw_campaign(const Game *g);

/* ---- levels.c: placing for a level, and its fight ------------------------- */
void open_level(Game *g, int level);
void update_level(Game *g);
void draw_level_board(const Game *g);
void draw_level(const Game *g);
void update_level_fight(Game *g);
void draw_level_fight(const Game *g);

/* ---- fight.c: watching the battle --------------------------------------- */
void start_fight(Game *g, const Sim *start, Seat seat);   /* goes back to the current screen after */
void update_fight(Game *g);
void draw_fight_board(const Game *g);
void draw_fight(const Game *g);

#endif
