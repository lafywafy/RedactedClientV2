#pragma once
#include "auth.h"

typedef struct { SDL_Texture *texture; bool slim,layers; } SkinPreview;
SkinPreview wardrobe_model(SDL_Renderer *r,SDL_Texture *fallback,SDL_Texture *profile,
                           bool slim,bool signed_in,bool preview);
void draw_wardrobe(SDL_Renderer *r,int w,int h,float center,bool busy);
bool wardrobe_event(SDL_Window *w,const SDL_Event *e,bool active,Account *session,bool busy);
bool wardrobe_poll(Account *session);
bool wardrobe_uploading(void);
void wardrobe_profile_changed(void);
void wardrobe_leave(void);
void wardrobe_destroy(void);
bool wardrobe_capes(const Account *session);
SDL_Texture *wardrobe_cape(bool preview);
bool wardrobe_cape_preview(void);
