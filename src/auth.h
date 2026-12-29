#pragma once
#include <SDL3/SDL.h>
typedef struct {
    char id[37],name[96],hash[65];
    bool active;
} Cape;

typedef struct {
    Cape *capes;
    int cape_count;
    char cape_id[37];
    char name[33], id[33];
    char *refresh, *token;
    char *skin_png;
    size_t skin_size;
    bool slim,temporary,fresh_login,browser_login;
    char xuid[32],client_id[37];
    char user_code[24];
    const char *verification_uri;
    Uint64 renew,expires;
    const char *error;
    const char *service;
    long http_status;
    SDL_AtomicInt cancel,done,finished,wait_seconds,sign_in_approved,device_ready;
} Account;
bool auth_init(void);
int SDLCALL fetch_public_skin(void *data);
void auth_quit(void);
void auth_clear(Account *a);
int SDLCALL authenticate(void *data);
// Uses an isolated job with a copy of the account ID, token and normalized PNG.
int SDLCALL upload_skin(void *data);
int SDLCALL equip_cape(void *data);
char *cape_texture_data(Account *job,const char *hash,size_t *size);
