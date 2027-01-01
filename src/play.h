#pragma once
#include <SDL3/SDL.h>

bool init_play(SDL_Renderer *renderer);
void destroy_play(void);
void layout_play(float scene_height);
void draw_play(SDL_Renderer *renderer,float scale,SDL_Texture *logo,int offset);
void blur_instances(void);
bool can_select_version(void);
void select_version(int index);
void select_local_instance(const char *dir,const char *game,const char *name);
void new_instance(void);
void manage_instance(const char *dir,const char *name,const char *game,const char *loader,bool pack);
typedef struct {
    char dir[40],name[120],game[32],loader[32],description[128];
    bool pack;
} LocalInstance;
int local_instance_count(void);
const LocalInstance *local_instance(int index);
void refresh_instances(bool pack);
void restore_instance(void);
void dismiss_play_controls(void);
bool play_popup_open(void);
bool play_event(const SDL_Event *event);
const char *selected_version(void);
typedef enum { PLAY_NONE, PLAY_STANDARD, PLAY_JOIN } PlayRequest;
PlayRequest take_play_request(void);
void play_status(const char *text,int progress,bool cancellable);

const char *selected_server(void);
void enable_server_icons(void);
void sync_server_board(void);
