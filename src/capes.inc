static void load_capes(Account *a,cJSON *profile)
{
    SDL_free(a->capes);
    a->capes=NULL;
    a->cape_count=0;
    cJSON *items=cJSON_GetObjectItemCaseSensitive(profile,"capes");
    if(!cJSON_IsArray(items)) return;
    int count=SDL_min(cJSON_GetArraySize(items),256);
    if(!count) return;
    a->capes=SDL_calloc(count,sizeof *a->capes);
    if(!a->capes) return;
    cJSON *entry;
    cJSON_ArrayForEach(entry,items) {
        const char *id=field(entry,"id");
        if(!id || !valid_id(id)) continue;
        if(a->cape_count>=count) break;
        Cape *cape=&a->capes[a->cape_count++];
        SDL_strlcpy(cape->id,id,sizeof cape->id);
        const char *alias=field(entry,"alias");
        SDL_utf8strlcpy(cape->name,alias?alias:"Cape",sizeof cape->name);
        const char *hash=texture_hash(field(entry,"url"));
        if(hash) SDL_strlcpy(cape->hash,hash,sizeof cape->hash);
        const char *state=field(entry,"state");
        cape->active=state && !strcmp(state,"ACTIVE");
    }
}

#define CAPE_ENDPOINT API "minecraft/profile/capes/active"

static bool change_cape(Account *a)
{
    if(!a->token || SDL_GetTicks()>=a->expires) {
        a->error="Session expired. Sign in again.";
        return false;
    }
    bool equip=*a->cape_id!=0;
    if(equip && !valid_id(a->cape_id)) return false;
    char body[64];
    SDL_snprintf(body,sizeof body,"{\"capeId\":\"%s\"}",a->cape_id);
#ifndef AUTH_TEST
    cJSON *profile=transfer(a,CAPE_ENDPOINT,equip?body:NULL,a->token,equip?CAPE_PUT:CAPE_DELETE);
#else
    cJSON *profile=request(a,CAPE_ENDPOINT,equip?body:NULL,a->token);
#endif
    bool ok=a->http_status>=200 && a->http_status<300 && !SDL_GetAtomicInt(&a->cancel);
    if(profile) {
        const char *owner=field(profile,"id");
        if(owner && strcmp(owner,a->id)) ok=false;
        cJSON *items=cJSON_GetObjectItemCaseSensitive(profile,"capes");
        if(cJSON_IsArray(items)) {
            const char *active="";
            cJSON *entry;
            cJSON_ArrayForEach(entry,items) {
                const char *state=field(entry,"state");
                if(state && !strcmp(state,"ACTIVE")) {
                    active=field(entry,"id");
                    break;
                }
            }
            if(!active || SDL_strcasecmp(active,a->cape_id)) ok=false;
        }
    }
    cJSON_Delete(profile);
    return ok;
}

int SDLCALL equip_cape(void *data)
{
    Account *job=data;
    job->error="Minecraft could not confirm the cape change.";
    if(change_cape(job)) job->error=NULL;
    SDL_SetAtomicInt(&job->done,1);
    return job->error?1:0;
}
