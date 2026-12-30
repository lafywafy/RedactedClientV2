#pragma once
#include <SDL3/SDL.h>

bool init_play(SDL_Renderer *renderer);
void destroy_play(void);
void layout_play(float scene_height);
void draw_play(SDL_Renderer *renderer,float scale,SDL_Texture *logo,int offset);
void draw_instances(SDL_Renderer *r,SDL_Texture *logo,int width,int y,float unit);
bool instance_event(const SDL_Event *event);
void new_instance(void);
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
