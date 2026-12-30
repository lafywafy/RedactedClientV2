#pragma once
#include <SDL3/SDL.h>

// Foot is the character's ground plane relative to the top of the scene.
void draw_clearing(SDL_Renderer *renderer,SDL_FRect scene,float center,float foot,int theme,float seconds);
void draw_home_details(SDL_Renderer *renderer,int w,int h,float foot,int theme,float seconds);
void draw_fireflies(SDL_Renderer *r,float width,float foot,float unit,int theme,float time,int count);
SDL_FRect sign_bounds(void);
void destroy_clearing(void);
void draw_underground(SDL_Renderer *renderer,int width,int y,int height,int theme);
