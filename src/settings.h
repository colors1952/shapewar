/*
 * settings.h - the player's preferences and the file that keeps them. No
 * graphics, and nothing here changes the fight: both PCs may differ.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

typedef enum { SET_FULLSCREEN, SET_GRAPHICS, SET_HP_BARS, SET_CHECKSUM, SET_FIGHT_SPEED, SET_COUNT } SettingId;

/* the values of each setting; the first is the default */
typedef enum { FULLSCREEN_OFF, FULLSCREEN_ON, FULLSCREEN_COUNT } Fullscreen;
typedef enum { GRAPHICS_PIXELATED, GRAPHICS_SHARP, GRAPHICS_COUNT } Graphics;   /* of the map and what is on it */
typedef enum { HP_BARS_DAMAGED, HP_BARS_ALWAYS, HP_BARS_OFF, HP_BARS_COUNT } HpBars;
typedef enum { CHECKSUM_ON, CHECKSUM_OFF, CHECKSUM_COUNT } Checksum;
enum { FIGHT_SPEED_COUNT = 5 };      /* value = speed shift: fights start at x(1 << value) */

typedef struct {
    int v[SET_COUNT];        /* the chosen value; all 0 = the defaults */
} Settings;

/* "HEALTH BARS: DAMAGED"; the next call overwrites it */
const char *settings_label(const Settings *s, SettingId id);
void settings_cycle(Settings *s, SettingId id);     /* next value, wrapping round */
/* A missing file, unknown names and unknown values leave the defaults. */
void settings_load(Settings *s, const char *path);
int  settings_save(const Settings *s, const char *path);   /* 1 if written */

#endif
