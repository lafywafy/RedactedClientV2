#pragma once
#include <SDL3/SDL.h>

// Bitmap fonts stay in memory. No game files are copied to the launcher.
void init_nametags(void);
void destroy_nametags(void);
void paint_sign_text(SDL_Surface *surface,int center,int top,const char *label,Uint32 ink);
void draw_nametag(SDL_Renderer *renderer,const char *name,const char *version,
                  float center,float head_top,float max_width,float model_height);
