#pragma once
#include <SDL3/SDL.h>
void model_event(const SDL_Event *event);
float model_scale(int w,int h);
void draw_thumbnail(SDL_Renderer *renderer,SDL_Texture *skin,bool slim,bool layers,SDL_FRect box);
// Returns the top of the head before idle motion, in viewport pixels.
float draw_model(SDL_Renderer *renderer, SDL_Texture *skin, bool slim, bool layers, float center, int w, int h, float seconds, bool follow);
float draw_model_with_cape(SDL_Renderer *r,SDL_Texture *skin,SDL_Texture *cape,bool slim,
    bool layers,float center,int w,int h,float t,bool follow,bool show_back);
