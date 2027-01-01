// Prism's loader indexes express the supported Minecraft release as a
// component requirement. Fabric and Quilt use intermediary mappings.
static bool mapped(int loader) { return loader==FABRIC || loader==QUILT; }

static const char *required_game(cJSON *entry) {
    cJSON *dep;
    each(dep,item(entry,"requires"))
        if(!strcmp(field(dep,"uid"),"net.minecraft")) return field(dep,"equals");
    return "";
}
static cJSON *index_for(Context *c,const char *uid) {
    return api(c,META_ROOT "/%s/index.json",uid);
}
// Loader builds can target older game releases. Compare dotted numeric parts
// directly so 1.21.10 precedes 1.21.9, regardless of build publication order.
static int SDLCALL newest_game_first(const void *lhs,const void *rhs) {
    const char *a=((const Project *)lhs)->game,*b=((const Project *)rhs)->game;
    while(*a && *b) {
        size_t na=strcspn(a,"."),nb=strcspn(b,".");
        if(na!=nb) return na>nb?-1:1;
        int order=strncmp(b,a,na);
        if(order) return order;
        a+=na;
        b+=nb;
        if(*a) a++;
        if(*b) b++;
    }
    return (*b!=0)-(*a!=0);
}
static bool list_games(Context *c) {
    CatalogJob *j=c->job;
    int loader=j->plan.loader;
    cJSON *index=index_for(c,mapped(loader)?"net.fabricmc.intermediary":component[loader]);
    cJSON *row;
    each(row,item(index,"versions")) {
        const char *mc=required_game(row);
        if(!*mc || strlen(mc)>=32 || strspn(mc,"0123456789.")!=strlen(mc) || !token(mc)) continue;
        if(mapped(loader) && strcmp(field(row,"type"),"release")) continue;
        int i=0;
        while(i<j->count && strcmp(mc,j->results[i].game)) i++;
        if(i==j->count && i<MAX_RESULTS) {
            copy_to(j->results[i].game,mc);
            j->count++;
        }
    }
    cJSON_Delete(index);
    SDL_qsort(j->results,j->count,sizeof j->results[0],newest_game_first);
    return j->count>0 || fail(c,"No supported releases found. Try again.");
}

static bool component_file(Context *c,const char *uid,const char *version,const char *mc,char *chosen) {
    cJSON *index=index_for(c,uid),*best=NULL,*row;
    each(row,item(index,"versions")) {
        const char *id=field(row,"version");
        if(!token(id) || (*version && strcmp(id,version))) continue;
        if(mc && strcmp(required_game(row),mc)) continue;
        if(!best) best=row;
        if(*version || cJSON_IsTrue(item(row,"recommended"))) {
            best=row;
            break;
        }
    }
    bool ok=false;
    if(best) {
        char url[512],path[1400];
        const char *id=field(best,"version");
        SDL_snprintf(url,sizeof url,META_ROOT "/%s/%s.json",uid,id);
        SDL_snprintf(path,sizeof path,"%s/%s.json",c->stage,uid);
        if(chosen) SDL_strlcpy(chosen,id,64);
        ok=download(c,url,path,field(best,"sha256"));
    }
    cJSON_Delete(index);
    return ok || fail(c,"No matching loader build found for this Minecraft version.");
}
static bool loader_profile(Context *c,const char *pin) {
    InstancePlan *p=&c->job->plan;
    if(!token(p->game) || p->loader<0 || p->loader>=LOADER_COUNT) return fail(c,"Invalid Minecraft or loader version.");
    bool mappings=mapped(p->loader);
    if(mappings && !component_file(c,"net.fabricmc.intermediary",p->game,p->game,NULL)) return false;
    return component_file(c,component[p->loader],pin,mappings?NULL:p->game,c->job->build);
}
