#pragma once
#include <SDL3/SDL.h>

// Foot is the character's ground plane relative to the top of the scene.
void draw_clearing(SDL_Renderer *renderer,SDL_FRect scene,float center,float foot,int theme,float seconds);
void destroy_clearing(void);
