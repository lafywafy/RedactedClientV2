// Only descend into this job's private staging directory. Archive entries
// are written as ordinary files, never as links.
static SDL_EnumerationResult SDLCALL discard_entry(void *unused,const char *dir,const char *name) {
    char path[2048];
    if(SDL_snprintf(path,sizeof path,"%s%s",dir,name)>=(int)sizeof path) return SDL_ENUM_FAILURE;
    SDL_PathInfo info;
    if(SDL_GetPathInfo(path,&info) && info.type==SDL_PATHTYPE_DIRECTORY)
        SDL_EnumerateDirectory(path,discard_entry,NULL);
    SDL_RemovePath(path);
    return SDL_ENUM_CONTINUE;
}

#include "manage_files.inc"

static bool save_profile(Context *c) {
    CatalogJob *j=c->job;
    InstancePlan *p=&j->plan;
    char path[1400],text[1024];
    SDL_snprintf(path,sizeof path,"%s/mmc-pack.json",c->stage);
    SDL_snprintf(text,sizeof text,"{\"formatVersion\":1,\"components\":["
        "{\"uid\":\"net.minecraft\",\"version\":\"%s\"},"
        "{\"uid\":\"%s\",\"version\":\"%s\"}]}",p->game,component[p->loader],j->build);
    if(!SDL_SaveFile(path,text,strlen(text))) return false;
    SDL_snprintf(path,sizeof path,"%s/instance.cfg",c->stage);
    SDL_snprintf(text,sizeof text,"[General]\nInstanceType=OneSix\nname=%s\n",p->name);
    if(!SDL_SaveFile(path,text,strlen(text))) return false;
    cJSON *profile=cJSON_CreateObject();
    cJSON_AddStringToObject(profile,"name",p->name);
    cJSON_AddStringToObject(profile,"minecraft",p->game);
    cJSON_AddStringToObject(profile,"loader",loader_names[p->loader]);
    cJSON_AddStringToObject(profile,"build",j->build);
    cJSON_AddBoolToObject(profile,"pack",p->pack);
    if(p->pack) {
        cJSON_AddStringToObject(profile,"source","Modrinth");
        cJSON_AddStringToObject(profile,"project",p->release.id);
        cJSON_AddStringToObject(profile,"release",p->release.file);
    }
    char *raw=cJSON_PrintUnformatted(profile);
    cJSON_Delete(profile);
    SDL_snprintf(path,sizeof path,"%s/instance.json",c->stage);
    bool ok=raw && SDL_SaveFile(path,raw,strlen(raw));
    cJSON_free(raw);
    return ok;
}

static bool create_instance(Context *c,Graph *graph) {
    CatalogJob *j=c->job;
    InstancePlan *p=&j->plan;
    if(!*data_root || strlen(data_root)>990) return fail(c,"Cannot access launcher storage.");
    if(!*p->name || strpbrk(p->name,"\r\n") || strspn(p->name," ")==strlen(p->name))
        return fail(c,"Enter a name for your instance.");
    unsigned char random[12];
    if(RAND_bytes(random,sizeof random)!=1) return false;
    char id[25],mods[1300];
    for(size_t i=0;i<sizeof random;i++) SDL_snprintf(id+i*2,3,"%02x",random[i]);
    SDL_snprintf(c->stage,sizeof c->stage,"%sinstances/.creating-%s",data_root,id);
    SDL_snprintf(j->folder,sizeof j->folder,"%sinstances/user-%s",data_root,id);
    SDL_snprintf(c->game,sizeof c->game,"%s/.minecraft",c->stage);
    SDL_snprintf(mods,sizeof mods,"%s/mods",c->game);
    SDL_PathInfo info;
    if(SDL_GetPathInfo(c->stage,&info) || SDL_GetPathInfo(j->folder,&info) || !SDL_CreateDirectory(c->stage))
        return fail(c,"Cannot create an isolated game folder.");
    if(!SDL_CreateDirectory(mods)) fail(c,"Could not create the mods folder.");
    else if(p->pack?install_pack(c):loader_profile(c,"") && resolve(c,graph,true)) {
        if(!save_profile(c)) fail(c,"Could not save the instance profile.");
        else {
            // A Windows virus scanner can briefly hold a new JAR open.
            for(int attempt=0;attempt<10 && !SDL_GetAtomicInt(&j->cancel);attempt++) {
                if(SDL_RenamePath(c->stage,j->folder)) return true;
                SDL_Delay(100);
            }
            fail(c,"Could not move the finished instance into the library.");
        }
    }
    SDL_EnumerateDirectory(c->stage,discard_entry,NULL);
    SDL_RemovePath(c->stage);
    return fail(c,"Could not finish the instance. Check available disk space.");
}

int SDLCALL run_catalog(void *data) {
    CatalogJob *j=data;
    Context c={.job=j,.curl=curl_easy_init()};
    bool ok=false;
    if(j->action==DELETE_PROFILE) ok=delete_profile(&c);
    else if(c.curl && j->plan.loader>=0 && j->plan.loader<LOADER_COUNT) {
        switch(j->action) {
        case LIST_GAMES: ok=list_games(&c); break;
        case FIND_PROJECTS: ok=search_projects(&c); break;
        case LIST_RELEASES: ok=pack_versions(&c); break;
        case ADD_MODS:
        case CHECK_MODS:
        case INSTALL_INSTANCE: {
            if(j->action==INSTALL_INSTANCE && j->plan.pack) {
                ok=create_instance(&c,NULL);
                break;
            }
            Graph *g=SDL_calloc(1,sizeof *g);
            if(g) {
                if(j->action==ADD_MODS) ok=add_mods(&c,g);
                else if(j->action==CHECK_MODS) ok=resolve(&c,g,false);
                else ok=create_instance(&c,g);
            }
            SDL_free(g);
            break;
        }
        }
    }
    curl_easy_cleanup(c.curl);
    if(!ok) fail(&c,"Could not complete the request. Please retry.");
    SDL_SetAtomicInt(&j->done,1);
    return ok?0:1;
}
