#pragma once
#include "auth.h"
// Preserve the current file if replacement fails. Windows scanners can briefly
// hold the new or previous file during a series of sign-ins and switches.
static inline bool replace_account_file(const char *tmp,const char *path) {
    if(SDL_RenamePath(tmp,path)) return true;
#ifdef _WIN32
    for(int delay=2;delay<=32;delay*=2) {
        SDL_Delay(delay);
        if(SDL_RenamePath(tmp,path)) return true;
    }
#endif
    return false;
}
bool secret_save(const char *id,const char *value);
char *secret_load(const char *id);
bool secret_remove(const char *id);
bool remember_account(const Account *a);
bool forget_account(const char *id);
void select_saved_account(const char *id);
int saved_accounts(Account *list,int capacity,int *active);
// The UI leaves the other profiles untouched until the login thread joins.
typedef struct {
    Account *target;
    const Account *others;
    int count;
} LoginJob;
int SDLCALL persistent_login(void *data);
