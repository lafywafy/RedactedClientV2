static bool compatible(cJSON *file,const char *game,int loader) {
    cJSON *games=item(file,"game_versions");
    if(!contains(games,game)) return false;
    return contains(item(file,"loaders"),loader_id[loader]);
}

static cJSON *primary_file(cJSON *release,bool pack) {
    cJSON *f,*first=NULL;
    each(f,item(release,"files")) {
        if(!ends_with(field(f,"filename"),pack?".mrpack":".jar")) continue;
        if(cJSON_IsTrue(item(f,"primary"))) return f;
        if(!first) first=f;
    }
    return first;
}
static const char *file_hash(cJSON *file) {
    cJSON *hashes=item(file,"hashes");
    const char *sha=field(hashes,"sha512");
    return *sha?sha:field(hashes,"sha1");
}
static cJSON *releases(Context *c,Project *p,bool pack) {
    InstancePlan *plan=&c->job->plan;
    if(!token(p->id)) return NULL;
    if(pack) return api(c,MR "/project/%s/version",p->id);
    return api(c,MR "/project/%s/version?game_versions=%%5B%%22%s%%22%%5D&loaders=%%5B%%22%s%%22%%5D",
               p->id,plan->game,loader_id[plan->loader]);
}
static void file_id(Project *p,cJSON *v) {
    copy_to(p->file,field(v,"id"));
}
static cJSON *match_file(Context *c,Project *p) {
    InstancePlan *plan=&c->job->plan;
    cJSON *root=NULL,*v=NULL;
    if(*p->file) {
        if(!token(p->file)) return NULL;
        v=root=api(c,MR "/version/%s",p->file);
    } else {
        root=releases(c,p,false);
        each(v,root) {
            if(compatible(v,plan->game,plan->loader) &&
               primary_file(v,false)) break;
        }
    }
    if(v && ((*p->file && strcmp(field(v,"id"),p->file)) || strcmp(field(v,"project_id"),p->id) ||
             !compatible(v,plan->game,plan->loader))) v=NULL;
    cJSON *result=v?cJSON_Duplicate(v,true):NULL;
    cJSON_Delete(root);
    if(result) file_id(p,result);
    return result;
}
static bool search_projects(Context *c) {
    CatalogJob *j=c->job;
    InstancePlan *p=&j->plan;
    char *query=curl_easy_escape(c->curl,p->query,0);
    if(!query) return false;
    cJSON *root;
    char facets[256];
    if(p->pack) copy_to(facets,"[[\"project_type:modpack\"],[\"client_side!=unsupported\"]]");
    else SDL_snprintf(facets,sizeof facets,"[[\"project_type:mod\"],[\"categories:%s\"],[\"versions:%s\"],[\"client_side!=unsupported\"]]",
                      loader_id[p->loader],p->game);
    char *encoded=curl_easy_escape(c->curl,facets,0);
    root=encoded?api(c,MR "/search?query=%s&facets=%s&limit=10&offset=%d&index=%s",
                     query,encoded,p->offset,*query?"relevance":"downloads"):NULL;
    curl_free(encoded);
    curl_free(query);
    if(!root) return false;
    cJSON *hits=item(root,"hits"),*hit;
    int total=number(root,"total_hits");
    j->more=p->offset+10<total;
    SDL_SetAtomicInt(&j->total,cJSON_GetArraySize(hits));
    each(hit,hits) {
        if(SDL_GetAtomicInt(&j->cancel) || j->count>=(int)SDL_arraysize(j->icons)) break;
        Project result={0};
        SDL_AddAtomicInt(&j->current,1);
        copy_to(result.id,field(hit,"project_id"));
        copy_to(result.name,field(hit,"title"));
        copy_to(result.author,field(hit,"author"));
        copy_to(result.summary,field(hit,"description"));
        copy_to(result.icon_url,field(hit,"icon_url"));
        cJSON *downloads=item(hit,"downloads");
        if(cJSON_IsNumber(downloads)) result.downloads=downloads->valuedouble;
        if(!token(result.id)) continue;
        if(!p->pack) {
            cJSON *v=match_file(c,&result);
            if(*j->error) { cJSON_Delete(v); break; }
            if(!v) continue;
            cJSON *f=primary_file(v,false);
            bool available=*field(f,"url") && *file_hash(f);
            cJSON_Delete(v);
            if(!available) { j->unavailable++; continue; }
        }
        j->icons[j->count]=project_icon(c,&result);
        j->results[j->count++]=result;
    }
    cJSON_Delete(root);
    return !*j->error;
}
static bool pack_versions(Context *c) {
    CatalogJob *j=c->job;
    Project project=j->plan.release;
    cJSON *root=releases(c,&project,true),*v;
    if(!root) return false;
    int offset=j->plan.offset;
    j->more=false;
    each(v,root) {
        if(j->count>=MAX_RESULTS) break;
        cJSON *f=primary_file(v,true);
        if(!f) continue;
        if(!*field(f,"url") || !*file_hash(f)) { j->unavailable++; continue; }
        cJSON *games=item(v,"game_versions"),*game;
        Project release=project;
        file_id(&release,v);
        copy_to(release.name,field(v,"name"));
        each(game,games) {
            const char *mc=value(game);
            if(!token(mc) || strlen(mc)>=sizeof release.game || *mc<'0' || *mc>'9') continue;
            copy_to(release.game,mc);
            for(int i=0;i<LOADER_COUNT && j->count<MAX_RESULTS;i++) {
                if(contains(item(v,"loaders"),loader_names[i])) {
                    if(offset>0) { offset--; continue; }
                    if(j->count==50) { j->more=true; break; }
                    release.loader=i;
                    j->results[j->count++]=release;
                }
            }
        }
    }
    cJSON_Delete(root);
    return true;
}

// Resolve a bounded work list. Deduplicate by project ID to handle
// cycles. A pinned dependency may never silently replace a different file.
typedef struct {
    Project files[1024];
    int count;
} Graph;
static bool enqueue(Context *c,Graph *g,Project p) {
    if(!token(p.id) || (*p.file && !token(p.file))) return fail(c,"Invalid dependency identifier.");
    for(int i=0;i<g->count;i++) {
        Project *prev=&g->files[i];
        if(strcmp(prev->id,p.id)) continue;
        if(*p.file && *prev->file && strcmp(prev->file,p.file))
            return fail(c,"Conflicting required versions for %s.",prev->name);
        if(*p.file) copy_to(prev->file,p.file);
        return true;
    }
    if(g->count>=(int)SDL_arraysize(g->files)) return fail(c,"Too many dependencies in this pack.");
    g->files[g->count++]=p;
    return true;
}
static bool dependencies(Context *c,Graph *g,cJSON *release) {
    cJSON *d;
    each(d,item(release,"dependencies")) {
        Project dep={0};
        if(strcmp(field(d,"dependency_type"),"required")) continue;
        copy_to(dep.id,field(d,"project_id"));
        copy_to(dep.file,field(d,"version_id"));
        if(!*dep.id && token(dep.file)) {
            cJSON *v=api(c,MR "/version/%s",dep.file);
            copy_to(dep.id,field(v,"project_id"));
            cJSON_Delete(v);
        }
        SDL_snprintf(dep.name,sizeof dep.name,"dependency %s",dep.id);
        if(!enqueue(c,g,dep)) return false;
    }
    return true;
}
static bool safe_path(const char *path);
static bool destination(Context *c,const char *name,char *out);
static bool resolve(Context *c,Graph *g,bool install) {
    CatalogJob *j=c->job;
    for(int i=0;i<j->plan.count;i++) if(!enqueue(c,g,j->plan.mods[i])) return false;
    int roots=g->count;
    for(int i=0;i<g->count;i++) {
        if(SDL_GetAtomicInt(&j->cancel)) return false;
        SDL_SetAtomicInt(&j->current,i+1);
        SDL_SetAtomicInt(&j->total,g->count);
        Project *p=&g->files[i];
        cJSON *v=match_file(c,p);
        if(!v) return fail(c,"No compatible file for %s. Change version or remove it.",p->name);
        cJSON *file=primary_file(v,false);
        const char *name=field(file,"filename");
        const char *url=field(file,"url");
        bool ok=true;
        if(!*url) ok=fail(c,"Download unavailable for %s. Choose another mod.",p->name);
        else if(!safe_path(name) || strchr(name,'/') || !ends_with(name,".jar") || !*file_hash(file))
            ok=fail(c,"Invalid or unverifiable mod file for %s.",p->name);
        if(ok) ok=dependencies(c,g,v);
        if(ok && install) {
            char path[2048],relative[800];
            SDL_snprintf(relative,sizeof relative,"mods/%s",name);
            ok=destination(c,relative,path) && download(c,url,path,file_hash(file));
        }
        cJSON_Delete(v);
        if(!ok) return false;
        if(i<j->plan.count) j->plan.mods[i]=*p;
    }
    j->dependencies=g->count-roots;
    return true;
}
