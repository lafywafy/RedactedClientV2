#pragma once
#include <SDL3/SDL.h>

bool init_play(SDL_Renderer *renderer);
void destroy_play(void);
void layout_play(float scene_height);
void draw_play(SDL_Renderer *renderer,float scale,SDL_Texture *logo);
bool play_event(const SDL_Event *event);
const char *selected_version(void);
typedef enum { PLAY_NONE, PLAY_STANDARD, PLAY_JOIN } PlayRequest;
PlayRequest take_play_request(void);
void play_status(const char *text,int progress,bool cancellable);

const char *selected_server(void);
void enable_server_icons(void);
void sync_server_board(void);
