#pragma once
#include <SDL3/SDL.h>
typedef struct {
    char name[33], id[33];
    char *refresh, *token;
    char *skin_png;
    size_t skin_size;
    bool slim;
    char xuid[32],client_id[37];
    Uint64 renew,expires;
    const char *error;
    SDL_AtomicInt cancel, done;
} Account;
bool auth_init(void);
void auth_quit(void);
void auth_clear(Account *a);
int SDLCALL authenticate(void *data);
// Uses an isolated job with a copy of the account ID, token and normalized PNG.
int SDLCALL upload_skin(void *data);


