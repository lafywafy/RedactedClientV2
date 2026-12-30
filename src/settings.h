#pragma once
#include <SDL3/SDL.h>
enum { WIDTH_PX, HEIGHT_PX, MEMORY, JVM, GAME_ARGS, ENV_VARS, PRE, WRAPPER, POST, J8_PATH, J25_PATH, SERVER_18, SERVER_26, FIELD_COUNT };
typedef struct {
    bool discord,maximized,tray,close,fullscreen;
    int accent,gpu,ambience,version_index;
    char instance_id[40];
    char field[FIELD_COUNT][1024];
} Preferences;
extern Preferences prefs;
extern const char *const versions[2];
extern char data_root[1024];
extern const char *themes[];
#define THEMES 12
void defaults(Preferences *p,SDL_Window *w);
void read_preferences(Preferences *p);
void load_settings(SDL_Window *w);
bool save_settings(const Preferences *p);
void update_ambience(bool focused,int volume);
void stop_ambience(void);
Uint32 tint(Uint32 rgb,int theme);
void desktop_tick(SDL_Window *w);
bool close_window(SDL_Window *w);
void desktop_quit(void);
