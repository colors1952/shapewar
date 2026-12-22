/* menu.c - the menus: what is on each one, and how they look and react. */
#include "game.h"
#include "draw.h"

#define REPO_URL "github.com/colors1952/shapewar"

typedef struct Button Button;
struct Button {
    const char *label;             /* NULL = labelled by `setting` and its value */
    void (*press)(Game *, const Button *);  /* NULL = not built yet: drawn dimmed, can't be clicked */
    Mode        to;                /* for go... */
    const char *status;            /* ...the status line that screen opens with; NULL = empty */
    SettingId   setting;           /* for change_setting */
    KeyboardKey key;               /* also pressed by this key; KEY_NULL = mouse only */
};

typedef struct {                   /* a title over a column of buttons */
    const char   *title;
    const char   *subtitle;        /* NULL = none */
    const Button *b;
    int           n;
} Menu;

static void go(Game *g, const Button *b)
{
    g->mode = b->to;
    say(g, "%s", b->status ? b->status : "");
}

static void quit_game(Game *g, const Button *b) { (void)b; g->quit = 1; }
static void open_repo(Game *g, const Button *b) { (void)g; (void)b; OpenURL("https://" REPO_URL); }

static void change_setting(Game *g, const Button *b)
{
    settings_cycle(&g->settings, b->setting);
    if (!settings_save(&g->settings, g->settings_path))
        TraceLog(LOG_WARNING, "could not save settings to %s", g->settings_path);
}

#define GO(text, mode, k)  { .label = text, .press = go, .to = mode, .key = k }
#define BACK_TO(mode)      GO("BACK [ESC]", mode, KEY_ESCAPE)
#define SETTING(id)        { .press = change_setting, .setting = id }
#define NOT_BUILT(text)    { .label = text }

static const Button MAIN_BUTTONS[] = {
    { .label = "MULTIPLAYER", .press = go, .to = MODE_PLACE,
      .status = "Place shapes on your half, then trade army codes with a friend." },
    GO("SINGLEPLAYER", MODE_SINGLEPLAYER, KEY_NULL),
    GO("SETTINGS", MODE_SETTINGS, KEY_NULL), GO("INFO", MODE_INFO, KEY_NULL),
    GO("QUIT [ESC]", MODE_QUIT, KEY_ESCAPE),
};
static const Button SINGLEPLAYER_BUTTONS[] = {
    GO("CAMPAIGN", MODE_CAMPAIGN, KEY_NULL),
    { .label = "SANDBOX", .press = go, .to = MODE_SANDBOX,
      .status = "Place shapes on both halves, then press SPACE to watch them fight." },
    BACK_TO(MODE_MENU),
};
static const Button INFO_BUTTONS[] = { { .label = REPO_URL, .press = open_repo }, BACK_TO(MODE_MENU) };
static const Button QUIT_BUTTONS[] = {
    { .label = "YES [ENTER]", .press = quit_game, .key = KEY_ENTER }, GO("NO [ESC]", MODE_MENU, KEY_ESCAPE),
};
static const Button SETTINGS_BUTTONS[] = {
    GO("VIDEO", MODE_VIDEO, KEY_NULL), NOT_BUILT("SOUND"),
    GO("INTERFACE", MODE_INTERFACE, KEY_NULL), GO("GAMEPLAY", MODE_GAMEPLAY, KEY_NULL),
    BACK_TO(MODE_MENU),
};
static const Button VIDEO_BUTTONS[] = { SETTING(SET_FULLSCREEN), BACK_TO(MODE_SETTINGS) };
static const Button INTERFACE_BUTTONS[] = {
    SETTING(SET_HP_BARS), SETTING(SET_CHECKSUM), BACK_TO(MODE_SETTINGS),
};
static const Button GAMEPLAY_BUTTONS[] = { SETTING(SET_FIGHT_SPEED), BACK_TO(MODE_SETTINGS) };

#define MENU(title, subtitle, buttons) { title, subtitle, buttons, sizeof buttons / sizeof buttons[0] }
/* one entry for each mode that main.c runs with update_menu and draw_menu */
static const Menu MENUS[MODE_COUNT] = {
    [MODE_MENU]      = MENU("SHAPEWAR", NULL, MAIN_BUTTONS),
    [MODE_SINGLEPLAYER] = MENU("SINGLEPLAYER", NULL, SINGLEPLAYER_BUTTONS),
    [MODE_INFO]      = MENU("INFO", "Shapewar is free and open source software. Get the source code here:",
                        INFO_BUTTONS),
    [MODE_QUIT]      = MENU("QUIT?", NULL, QUIT_BUTTONS),
    [MODE_SETTINGS]  = MENU("SETTINGS", NULL, SETTINGS_BUTTONS),
    [MODE_VIDEO]     = MENU("VIDEO", NULL, VIDEO_BUTTONS),
    [MODE_INTERFACE] = MENU("INTERFACE", NULL, INTERFACE_BUTTONS),
    [MODE_GAMEPLAY]  = MENU("GAMEPLAY", "Speed every fight starts at. UP/DOWN still changes it.",
                        GAMEPLAY_BUTTONS),
};

/* shared by update_menu and draw_menu so clicks land where buttons are drawn */
static Rectangle button_rect(int i)
{
    return (Rectangle){ MAP_PX / 2 - 280, 250 + i * 76, 560, 60 };
}

static int button_hot(const Menu *m, int i)
{
    return m->b[i].press && CheckCollisionPointRec(GetMousePosition(), button_rect(i));
}

static int button_pressed(const Menu *m, int i)
{
    const Button *b = &m->b[i];
    return b->press && ((button_hot(m, i) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) ||
                        (b->key != KEY_NULL && IsKeyPressed(b->key)));
}

void update_menu(Game *g)
{
    const Menu *m = &MENUS[g->mode];
    for (int i = 0; i < m->n; i++)
        if (button_pressed(m, i)) { m->b[i].press(g, &m->b[i]); return; }
}

void draw_menu(const Game *g)
{
    const Menu *m = &MENUS[g->mode];
    DrawText(m->title, MAP_PX / 2 - MeasureText(m->title, 80) / 2, 110, 80, RAYWHITE);
    if (m->subtitle) DrawText(m->subtitle, MAP_PX / 2 - MeasureText(m->subtitle, 20) / 2, 208, 20, LIGHTGRAY);
    for (int i = 0; i < m->n; i++) {
        Rectangle r = button_rect(i);
        int hot = button_hot(m, i);
        const char *label = m->b[i].label ? m->b[i].label : settings_label(&g->settings, m->b[i].setting);
        Color ink = !m->b[i].press ? (Color){ 90, 92, 100, 255 } : hot ? YELLOW : RAYWHITE;
        DrawRectangleRec(r, hot ? (Color){ 52, 56, 68, 255 } : (Color){ 36, 39, 48, 255 });
        DrawRectangleLinesEx(r, 2, ink);
        DrawText(label, (int)(r.x + r.width / 2) - MeasureText(label, 30) / 2,
                 (int)r.y + 15, 30, ink);
    }
}
