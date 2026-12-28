#pragma once
#include <SDL3/SDL.h>

// The first two slots point to the launcher's built-in and signed-in textures.
enum { SKIN_DEFAULT, SKIN_PROFILE, SKIN_IMPORTED };
typedef struct {
    int id;
    char name[96];
    bool slim,star,legacy;
} SkinItem;

typedef struct {
    SkinItem *items;
    int count,capacity,local;
    bool local_slim,readonly;
} SkinLibrary;

bool skins_open(SkinLibrary *lib);
bool skins_save(const SkinLibrary *lib);
const char *skins_import(SkinLibrary *lib,const char *path);
const char *skins_copy(SkinLibrary *lib,SDL_Surface *s,const char *name,bool slim);
bool skins_remove(SkinLibrary *lib,int index);
SDL_Surface *skin_pixels(int id);
SDL_Surface *skin_decode(const void *png,size_t length);
SDL_Surface *skin_default(void);
char *skin_encode(SDL_Surface *source,size_t *length);
