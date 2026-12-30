#pragma once
#include <SDL3/SDL.h>
// Horizontal offsets in the standard 64 x 32 Java cape texture.
enum { CAPE_OUTER_U=1, CAPE_INNER_U=12 };
void model_event(const SDL_Event *event);
void model_turn_to(bool back);
void model_clear_turn(void);
float model_scale(int w,int h);
void draw_thumbnail(SDL_Renderer *renderer,SDL_Texture *skin,bool slim,bool layers,SDL_FRect box);
// Returns the top of the head before idle motion, in viewport pixels.
float draw_model(SDL_Renderer *renderer, SDL_Texture *skin, bool slim, bool layers, float center, int w, int h, float seconds, bool follow);
float draw_model_with_cape(SDL_Renderer *r,SDL_Texture *skin,SDL_Texture *cape,bool slim,
    bool layers,float center,int w,int h,float t,bool follow);
