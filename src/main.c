/*
 * main.c - the 2D front end's (raylib) window and main loop: each frame it updates and
 * draws the current mode's screen (game.h).
 * A 3D view later = replace the drawing in draw.c, place.c and fight.c with Camera3D +
 * DrawCube / DrawSphere / DrawModel calls that use the same unit positions (x/FIX, y/FIX)
 * plus a height. Nothing in the core needs to change.
 */
#include "game.h"
#include "draw.h"
#include "rlgl.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const Color BACK_C = { 24, 26, 32, 255 };

/* raylib's built-in 'S' is its '5' made one pixel wider, so the two can't be
 * told apart in an army code. Notched corners make it read as curved: the same
 * trick the font already uses to tell 'B' from '8'. '#' = ink; same 6x10
 * cell as the original glyph. NULL-terminated. */
static const char *const GLYPH_S[] = {
    "......",
    ".#####",
    "#.....",
    "#.....",
    ".####.",
    ".....#",
    ".....#",
    "#####.",
    "......",
    "......",
    NULL
};

/* Redraw one glyph of a loaded font in place; rows (NULL-terminated) must
 * match its cell exactly. */
static void set_glyph(Font f, int ch, const char *const rows[])
{
    Rectangle r = f.recs[GetGlyphIndex(f, ch)];
    Image img = GenImageColor((int)r.width, (int)r.height, (Color){ 255, 255, 255, 0 });
    for (int y = 0; y < img.height; y++) {
        assert(rows[y] && strlen(rows[y]) == (size_t)img.width);
        for (int x = 0; x < img.width; x++)
            if (rows[y][x] == '#') ImageDrawPixel(&img, x, y, WHITE);
    }
    assert(rows[img.height] == NULL);
    ImageFormat(&img, f.texture.format);
    UpdateTextureRec(f.texture, r, img.data);
    UnloadImage(img);
}

static const struct {
    void (*update)(Game *);
    void (*draw_board)(const Game *);      /* NULL: this screen has no map */
    void (*draw)(const Game *);
} MODES[MODE_COUNT] = {
    [MODE_MENU]          = { update_menu,         NULL,                  draw_menu         },
    [MODE_SINGLEPLAYER]  = { update_menu,         NULL,                  draw_menu         },
    [MODE_INFO]          = { update_menu,         NULL,                  draw_menu         },
    [MODE_QUIT]          = { update_menu,         NULL,                  draw_menu         },
    [MODE_SETTINGS]      = { update_menu,         NULL,                  draw_menu         },
    [MODE_VIDEO]         = { update_menu,         NULL,                  draw_menu         },
    [MODE_INTERFACE]     = { update_menu,         NULL,                  draw_menu         },
    [MODE_GAMEPLAY]      = { update_menu,         NULL,                  draw_menu         },
    [MODE_PLACE]         = { update_place,        draw_place_board,      draw_place        },
    [MODE_TYPE_CODE]     = { update_type_code,    draw_type_code_board,  draw_type_code    },
    [MODE_SANDBOX]       = { update_sandbox,      draw_sandbox_board,    draw_sandbox      },
    [MODE_FIGHT]         = { update_fight,        draw_fight_board,      draw_fight        },
    [MODE_CAMPAIGN]      = { update_campaign,     NULL,                  draw_campaign     },
    [MODE_LEVEL]         = { update_level,        draw_level_board,      draw_level        },
    [MODE_LEVEL_FIGHT]   = { update_level_fight,  draw_fight_board,      draw_level_fight  },
    [MODE_COMPLETE]      = { update_menu,         NULL,                  draw_menu         },
    [MODE_RESET]         = { update_menu,         NULL,                  draw_menu         },
};

/* ---- window ------------------------------------------------------------- */
/* The game is laid out for MAP_PX x WIN_H; fullscreen scales that up and
 * centres it, as far as a big pixel stays a whole number of pixels on the screen.
 * Returns the camera to draw with and maps the mouse back. */
static Camera2D fit_window(int fullscreen)
{
    if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) != fullscreen) ToggleBorderlessWindowed();
    float w = (float)GetScreenWidth(), h = (float)GetScreenHeight();
    float zoom = floorf(fminf(w / MAP_PX, h / WIN_H) * BIG_PX) / BIG_PX;
    Vector2 offset = { floorf((w - MAP_PX * zoom) / 2), floorf((h - WIN_H * zoom) / 2) };
    SetMouseOffset((int)-offset.x, (int)-offset.y);
    SetMouseScale(1 / zoom, 1 / zoom);
    return (Camera2D){ .offset = offset, .zoom = zoom };
}

/* ---- pixelated graphics -------------------------------------------------- */
static void paint_board(RenderTexture2D canvas, const Game *g)
{
    BeginTextureMode(canvas);
    ClearBackground(BACK_C);
    BeginMode2D((Camera2D){ .zoom = 1.0f / BIG_PX });
    MODES[g->mode].draw_board(g);
    EndMode2D();
    EndTextureMode();
}

static void draw_canvas(RenderTexture2D canvas)
{
    rlDrawRenderBatchActive();
    rlDisableColorBlend();                 /* painting see-through things left holes in its alpha */
    DrawTexturePro(canvas.texture, (Rectangle){ 0, 0, (float)canvas.texture.width, (float)-canvas.texture.height },
                   (Rectangle){ 0, 0, MAP_PX, MAP_PY }, (Vector2){ 0 }, 0, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
}

int main(int argc, char **argv)
{
    static Game g;
    for (int m = 0; m < MODE_COUNT; m++) assert(MODES[m].update && MODES[m].draw);
    g.rng = (uint32_t)time(NULL);
    g.mode = MODE_MENU;
    g.sel = U_CIRCLE;
    g.sel_goal = UNIT_DEFS[U_CIRCLE].goal;
    lobby_init(&g.lobby, (Rules){ .budget = MULTIPLAYER_BUDGET });
    g.sandbox.rules = (Rules){ .budget = NO_BUDGET };
    if (argc > 1) {                                  /* ./shapewar <opponent code> */
        import_text(&g, argv[1]);
        g.mode = MODE_PLACE;
    }

    InitWindow(MAP_PX, WIN_H, "Shapewar prototype");
    SetExitKey(KEY_NULL);                            /* ESC = back, not quit */
    SetTargetFPS(60);
    set_glyph(GetFontDefault(), 'S', GLYPH_S);
    snprintf(g.settings_path, sizeof g.settings_path, "%sshapewar.cfg", GetApplicationDirectory());
    settings_load(&g.settings, g.settings_path);
    snprintf(g.campaign.path, sizeof g.campaign.path, "%sshapewar.sav", GetApplicationDirectory());
    g.campaign.loaded = campaign_load(&g.campaign.save, g.campaign.path);

    RenderTexture2D canvas = LoadRenderTexture(MAP_PX / BIG_PX, MAP_PY / BIG_PX);

    while (!g.quit && !WindowShouldClose()) {
        Camera2D view = fit_window(g.settings.v[SET_FULLSCREEN] == FULLSCREEN_ON);
        MODES[g.mode].update(&g);
        int board = MODES[g.mode].draw_board != NULL;
        int pixelated = board && g.settings.v[SET_GRAPHICS] == GRAPHICS_PIXELATED;
        if (pixelated) paint_board(canvas, &g);
        BeginDrawing();
        ClearBackground(BACK_C);
        BeginScissorMode((int)view.offset.x, (int)view.offset.y, (int)(MAP_PX * view.zoom), (int)(WIN_H * view.zoom));
        BeginMode2D(view);
        if (pixelated) draw_canvas(canvas);
        else if (board) MODES[g.mode].draw_board(&g);
        MODES[g.mode].draw(&g);
        EndMode2D();
        EndScissorMode();
        EndDrawing();
    }
    UnloadRenderTexture(canvas);
    CloseWindow();
    return 0;
}
