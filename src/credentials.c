#include "credentials.h"
#include "settings.h"
#include "../vendor/cJSON.h"
#include <string.h>

static bool valid(const char *id) {
    return id && strlen(id)==32 && strspn(id,"0123456789abcdefABCDEF")==32;
}

// Only names, UUIDs and the last active UUID belong in the index.
static cJSON *index_read(void) {
    char path[1100];
    SDL_snprintf(path,sizeof path,"%saccounts.json",data_root);
    SDL_PathInfo info;
    if(!*data_root) return NULL;
    if(!SDL_GetPathInfo(path,&info)) return cJSON_CreateObject();
    if(info.size>65536) return NULL;
    char *raw=SDL_LoadFile(path,NULL);
    cJSON *root=raw?cJSON_Parse(raw):NULL;
    SDL_free(raw);
    if(cJSON_IsObject(root)) return root;
    cJSON_Delete(root);
    return NULL;
}

static bool index_write(cJSON *root) {
    char path[1100],tmp[1120];
    SDL_snprintf(path,sizeof path,"%saccounts.json",data_root);
    SDL_snprintf(tmp,sizeof tmp,"%s.tmp",path);
    char *raw=cJSON_PrintUnformatted(root);
    bool ok=raw && SDL_SaveFile(tmp,raw,strlen(raw)) && replace_account_file(tmp,path);
    if(!ok && raw) SDL_RemovePath(tmp);
    cJSON_free(raw);
    return ok;
}

int saved_accounts(Account *list,int capacity,int *active) {
    cJSON *root=index_read(),*entry;
    const char *selected=cJSON_GetStringValue(cJSON_GetObjectItem(root,"active"));
    int count=0;
    *active=-1;
    cJSON_ArrayForEach(entry,root) {
        if(count>=capacity || !valid(entry->string) || !cJSON_IsString(entry)) continue;
        Account *a=&list[count];
        SDL_zero(*a);
        SDL_strlcpy(a->id,entry->string,sizeof a->id);
        SDL_utf8strlcpy(a->name,entry->valuestring,sizeof a->name);
        if(selected && !strcmp(selected,a->id)) *active=count;
        count++;
    }
    cJSON_Delete(root);
    return count;
}

bool remember_account(const Account *a) {
    if(!valid(a->id) || !a->refresh || !*a->refresh) return false;
    cJSON *root=index_read();
    if(!root) return false;
    bool existed=cJSON_HasObjectItem(root,a->id);
    cJSON_DeleteItemFromObject(root,a->id);
    cJSON_DeleteItemFromObject(root,"active");
    bool ok=cJSON_AddStringToObject(root,a->id,a->name) &&
        cJSON_AddStringToObject(root,"active",a->id) && secret_save(a->id,a->refresh);
    if(ok && !index_write(root)) {
        if(!existed) secret_remove(a->id);
        ok=false;
    }
    cJSON_Delete(root);
    return ok;
}

void select_saved_account(const char *id) {
    cJSON *root=index_read();
    if(root && cJSON_HasObjectItem(root,id)) {
        cJSON_DeleteItemFromObject(root,"active");
        if(cJSON_AddStringToObject(root,"active",id)) index_write(root);
    }
    cJSON_Delete(root);
}

bool forget_account(const char *id) {
    if(!valid(id)) return false;
    cJSON *root=index_read();
    if(!root) return false;
    bool ok=true;
    if(cJSON_HasObjectItem(root,id)) {
        const char *active=cJSON_GetStringValue(cJSON_GetObjectItem(root,"active"));
        if(active && !strcmp(active,id)) cJSON_DeleteItemFromObject(root,"active");
        cJSON_DeleteItemFromObject(root,id);
        ok=secret_remove(id) && index_write(root);
    }
    cJSON_Delete(root);
    return ok;
}

// A duplicate Add must not overwrite a working login or change the active
// profile. A saved entry without a live session can still be reconnected.
static void check_addition(const LoginJob *job) {
    Account *a=job->target;
    for(int i=0;i<job->count;i++) {
        const Account *old=&job->others[i];
        if(SDL_strcasecmp(old->id,a->id) || !old->token || old->temporary || SDL_GetTicks()>=old->renew) continue;
        a->service="Account already added";
        a->http_status=0;
        a->error="This Java profile is already signed in. Choose a different Microsoft account on the verification page.";
        return;
    }
}

// Runs on the login thread. A locked store must never start interactive sign-in.
int SDLCALL persistent_login(void *data) {
    const LoginJob *job=data;
    Account *a=job->target;
    a->service=NULL;
    a->http_status=0;
    char expected[33];
    SDL_strlcpy(expected,a->id,sizeof expected);
    if(*expected && !a->refresh) {
        a->refresh=valid(expected)?secret_load(expected):NULL;
        if(!a->refresh) {
#ifdef _WIN32
            static char reason[256]; // Only one login worker runs at a time.
            SDL_snprintf(reason,sizeof reason,"%s Use Add Microsoft account to reconnect this account.",
                         valid(expected)?SDL_GetError():"Invalid account identifier.");
            a->error=reason;
#else
            a->error="Could not unlock this saved account. Unlock your keyring or sign in again.";
#endif
            SDL_SetAtomicInt(&a->finished,1);
            return 1;
        }
    }
    authenticate(a);
    if(!a->error && *expected && strcmp(a->id,expected)) a->error="Saved account does not match the Java profile.";
    if(!a->error && a->fresh_login) check_addition(job);
    if(!a->error && !SDL_GetAtomicInt(&a->cancel)) a->temporary=!remember_account(a);
    SDL_SetAtomicInt(&a->finished,1);
    return a->error!=NULL;
}
