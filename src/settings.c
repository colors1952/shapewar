/* settings.c - see settings.h. The file is one "name=VALUE" line per setting. */
#include "settings.h"
#include <stdio.h>
#include <string.h>

/* Sized by the enums: a value with no text is a NULL hole, which the save/load
 * round trip in test.c trips over. */
static const char *const FULLSCREEN_TXT[FULLSCREEN_COUNT] = { [FULLSCREEN_OFF] = "OFF", [FULLSCREEN_ON] = "ON" };
static const char *const GRAPHICS_TXT[GRAPHICS_COUNT] = { [GRAPHICS_PIXELATED] = "PIXELATED", [GRAPHICS_SHARP] = "SHARP" };
static const char *const HP_BARS_TXT[HP_BARS_COUNT] = {
    [HP_BARS_DAMAGED] = "DAMAGED", [HP_BARS_ALWAYS] = "ALWAYS", [HP_BARS_OFF] = "OFF",
};
static const char *const CHECKSUM_TXT[CHECKSUM_COUNT] = { [CHECKSUM_ON] = "ON", [CHECKSUM_OFF] = "OFF" };
static const char *const FIGHT_SPEED_TXT[FIGHT_SPEED_COUNT] = { "X1", "X2", "X4", "X8", "X16" };

static const struct {
    const char        *name;            /* in the file */
    const char        *label;           /* on screen */
    const char *const *choice;          /* indexed by value */
    int                n;
} DEFS[SET_COUNT] = {
    [SET_FULLSCREEN]  = { "fullscreen",  "FULLSCREEN",   FULLSCREEN_TXT,  FULLSCREEN_COUNT },
    [SET_GRAPHICS]    = { "graphics",    "GRAPHICS",     GRAPHICS_TXT,    GRAPHICS_COUNT },
    [SET_HP_BARS]     = { "health_bars", "HEALTH BARS",  HP_BARS_TXT,     HP_BARS_COUNT },
    [SET_CHECKSUM]    = { "checksum",    "SIM CHECKSUM", CHECKSUM_TXT,    CHECKSUM_COUNT },
    [SET_FIGHT_SPEED] = { "fight_speed", "FIGHT SPEED",  FIGHT_SPEED_TXT, FIGHT_SPEED_COUNT },
};

const char *settings_label(const Settings *s, SettingId id)
{
    static char out[40];
    snprintf(out, sizeof out, "%s: %s", DEFS[id].label, DEFS[id].choice[s->v[id]]);
    return out;
}

void settings_cycle(Settings *s, SettingId id)
{
    s->v[id] = (s->v[id] + 1) % DEFS[id].n;
}

void settings_load(Settings *s, const char *path)
{
    *s = (Settings){ 0 };
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[64], name[32], value[32];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%31[^=]=%31s", name, value) != 2) continue;
        for (int id = 0; id < SET_COUNT; id++) {
            if (strcmp(name, DEFS[id].name)) continue;
            for (int c = 0; c < DEFS[id].n; c++)
                if (!strcmp(value, DEFS[id].choice[c])) s->v[id] = c;
        }
    }
    fclose(f);
}

int settings_save(const Settings *s, const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    for (int id = 0; id < SET_COUNT; id++) fprintf(f, "%s=%s\n", DEFS[id].name, DEFS[id].choice[s->v[id]]);
    return fclose(f) == 0;
}
