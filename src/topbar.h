#pragma once
#include <SDL3/SDL.h>
bool init_bar(SDL_Renderer *renderer, SDL_Surface *icon);
bool draw_ui(SDL_Renderer *renderer, int width, int height, int scene_height);
void destroy_bar(void);
SDL_HitTestResult SDLCALL bar_hit_test(SDL_Window *window, const SDL_Point *point, void *data);
bool handle_bar_event(SDL_Window *window, const SDL_Event *event);
enum { WARDROBE, HOME, SHOP, SETTINGS };
int current_page(void);
int launcher_volume(void);
void draw_page(SDL_Renderer *r,int w,int h,float time);
void select_page(int target);
void open_options(SDL_Window *w,int index);
void draw_options(SDL_Renderer *r,SDL_Texture *trees,int width,int h,int bar,float time);
bool poll_account(SDL_Window *window);
void restore_accounts(SDL_Window *window);
int home_offset(int height,float frame_seconds);
bool home_scrolling(void);
void show_versions(void);
