static bool compatible(cJSON *file,bool cf,const char *game,int loader) {
    cJSON *games=item(file,cf?"gameVersions":"game_versions");
    if(!contains(games,game)) return false;
    if(cf) return cJSON_IsTrue(item(file,"isAvailable")) && !cJSON_IsTrue(item(file,"isServerPack")) &&
        contains(games,loader_names[loader]);
    return contains(item(file,"loaders"),loader_id[loader]);
}
static bool curse_distribution(Context *c,const char *id,int *category) {
    if(!token(id)) return false;
    cJSON *root=api(c,CF "/mods/%s",id);
    cJSON *project=item(root,"data");
    bool ok=number(project,"id")==SDL_atoi(id) && !cJSON_IsFalse(item(project,"allowModDistribution"));
    if(category) *category=number(project,"classId");
    cJSON_Delete(root);
    return ok || fail(c,"CurseForge project %s blocks third-party downloads.",id);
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
static const char *file_hash(cJSON *file,bool cf) {
    cJSON *hashes=item(file,"hashes"),*h;
    if(!cf) {
        const char *sha=field(hashes,"sha512");
        return *sha?sha:field(hashes,"sha1");
    }
    each(h,hashes) if(number(h,"algo")==1) return field(h,"value");
    return "";
}
static cJSON *releases(Context *c,Project *p,bool pack) {
    InstancePlan *plan=&c->job->plan;
    if(!token(p->id)) return NULL;
    if(pack) return p->curse?api(c,CF "/mods/%s/files?pageSize=50&index=%d",p->id,plan->offset):
                             api(c,MR "/project/%s/version",p->id);
    if(p->curse) return api(c,CF "/mods/%s/files?gameVersion=%s&modLoaderType=%d&pageSize=50",
                            p->id,plan->game,cf_loader[plan->loader]);
    return api(c,MR "/project/%s/version?game_versions=%%5B%%22%s%%22%%5D&loaders=%%5B%%22%s%%22%%5D",
               p->id,plan->game,loader_id[plan->loader]);
}
static void file_id(Project *p,cJSON *v) {
    if(p->curse) SDL_snprintf(p->file,sizeof p->file,"%d",number(v,"id"));
    else copy_to(p->file,field(v,"id"));
}
static cJSON *match_file(Context *c,Project *p) {
    InstancePlan *plan=&c->job->plan;
    cJSON *root=NULL,*v=NULL;
    if(*p->file) {
        if(!token(p->file)) return NULL;
        if(p->curse) {
            root=api(c,CF "/mods/%s/files/%s",p->id,p->file);
            v=item(root,"data");
        } else v=root=api(c,MR "/version/%s",p->file);
    } else {
        root=releases(c,p,false);
        each(v,p->curse?item(root,"data"):root) {
            if(compatible(v,p->curse,plan->game,plan->loader) &&
               (p->curse?ends_with(field(v,"fileName"),".jar"):primary_file(v,false)!=NULL)) break;
        }
    }
    if(v && *p->file && (p->curse?number(v,"id")!=SDL_atoi(p->file):strcmp(field(v,"id"),p->file))) v=NULL;
    bool resource=p->curse && plan->pack && ends_with(field(v,"fileName"),".zip");
    bool allowed=resource?contains(item(v,"gameVersions"),plan->game) && cJSON_IsTrue(item(v,"isAvailable")):
        compatible(v,p->curse,plan->game,plan->loader);
    if(v && (!allowed ||
       (p->curse?number(v,"modId")!=SDL_atoi(p->id):strcmp(field(v,"project_id"),p->id)))) v=NULL;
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
    if(p->curse) {
        char filter[128]="";
        if(!p->pack) SDL_snprintf(filter,sizeof filter,"&gameVersion=%s&modLoaderType=%d",p->game,cf_loader[p->loader]);
        root=api(c,CF "/mods/search?gameId=432&classId=%d&searchFilter=%s&pageSize=10&index=%d%s%s",
                 p->pack?4471:6,query,p->offset,filter,*query?"":"&sortField=2&sortOrder=desc");
    } else {
        char facets[256];
        if(p->pack) copy_to(facets,"[[\"project_type:modpack\"],[\"client_side!=unsupported\"]]");
        else SDL_snprintf(facets,sizeof facets,"[[\"project_type:mod\"],[\"categories:%s\"],[\"versions:%s\"],[\"client_side!=unsupported\"]]",
                          loader_id[p->loader],p->game);
        char *encoded=curl_easy_escape(c->curl,facets,0);
        root=encoded?api(c,MR "/search?query=%s&facets=%s&limit=10&offset=%d&index=%s",
                         query,encoded,p->offset,*query?"relevance":"downloads"):NULL;
        curl_free(encoded);
    }
    curl_free(query);
    if(!root) return false;
    cJSON *hits=item(root,p->curse?"data":"hits"),*hit;
    int total=p->curse?number(item(root,"pagination"),"totalCount"):number(root,"total_hits");
    j->more=p->offset+10<total && (!p->curse || p->offset+10<10000);
    SDL_SetAtomicInt(&j->total,cJSON_GetArraySize(hits));
    each(hit,hits) {
        if(SDL_GetAtomicInt(&j->cancel) || j->count>=(int)SDL_arraysize(j->icons)) break;
        Project result={.curse=p->curse};
        SDL_AddAtomicInt(&j->current,1);
        if(result.curse) {
            if(cJSON_IsFalse(item(hit,"allowModDistribution"))) {
                j->blocked++;
                continue;
            }
            SDL_snprintf(result.id,sizeof result.id,"%d",number(hit,"id"));
            copy_to(result.name,field(hit,"name"));
            copy_to(result.author,field(cJSON_GetArrayItem(item(hit,"authors"),0),"name"));
            copy_to(result.summary,field(hit,"summary"));
            copy_to(result.icon_url,field(item(hit,"logo"),"thumbnailUrl"));
            if(!*result.icon_url) copy_to(result.icon_url,field(item(hit,"logo"),"url"));
        } else {
            copy_to(result.id,field(hit,"project_id"));
            copy_to(result.name,field(hit,"title"));
            copy_to(result.author,field(hit,"author"));
            copy_to(result.summary,field(hit,"description"));
            copy_to(result.icon_url,field(hit,"icon_url"));
        }
        cJSON *downloads=item(hit,result.curse?"downloadCount":"downloads");
        if(cJSON_IsNumber(downloads)) result.downloads=downloads->valuedouble;
        if(!token(result.id)) continue;
        if(!p->pack) {
            cJSON *v=match_file(c,&result);
            if(*j->error) { cJSON_Delete(v); break; }
            if(!v) continue;
            cJSON *f=result.curse?v:primary_file(v,false);
            bool available=*field(f,result.curse?"downloadUrl":"url") && *file_hash(f,result.curse);
            cJSON_Delete(v);
            if(!available) { j->blocked++; continue; }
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
    bool cf=project.curse;
    cJSON *root=releases(c,&project,true),*v;
    if(!root) return false;
    int offset=cf?0:j->plan.offset;
    j->more=cf && j->plan.offset+50<number(item(root,"pagination"),"totalCount");
    each(v,cf?item(root,"data"):root) {
        if(j->count>=MAX_RESULTS) break;
        cJSON *f=cf?v:primary_file(v,true);
        if(!f || (cf && (!cJSON_IsTrue(item(v,"isAvailable")) || cJSON_IsTrue(item(v,"isServerPack")) ||
            !ends_with(field(v,"fileName"),".zip")))) continue;
        if(!*field(f,cf?"downloadUrl":"url") || !*file_hash(f,cf)) { j->blocked++; continue; }
        cJSON *games=item(v,cf?"gameVersions":"game_versions"),*game;
        Project release=project;
        file_id(&release,v);
        copy_to(release.name,field(v,cf?"displayName":"name"));
        each(game,games) {
            const char *mc=value(game);
            if(!token(mc) || strlen(mc)>=sizeof release.game || *mc<'0' || *mc>'9') continue;
            copy_to(release.game,mc);
            for(int i=0;i<LOADER_COUNT && j->count<MAX_RESULTS;i++) {
                if(contains(cf?games:item(v,"loaders"),loader_names[i])) {
                    if(offset>0) { offset--; continue; }
                    if(!cf && j->count==50) { j->more=true; break; }
                    release.loader=i;
                    j->results[j->count++]=release;
                }
            }
        }
    }
    cJSON_Delete(root);
    return true;
}

// Resolve a bounded work list. Identity is provider + project, including
// cycles. A pinned dependency may never silently replace a different file.
typedef struct {
    Project files[1024];
    int count;
} Graph;
static bool enqueue(Context *c,Graph *g,Project p) {
    if(!token(p.id) || (*p.file && !token(p.file))) return fail(c,"Invalid dependency identifier.");
    for(int i=0;i<g->count;i++) {
        Project *prev=&g->files[i];
        if(prev->curse!=p.curse || strcmp(prev->id,p.id)) continue;
        if(*p.file && *prev->file && strcmp(prev->file,p.file))
            return fail(c,"Conflicting required versions for %s.",prev->name);
        if(*p.file) copy_to(prev->file,p.file);
        return true;
    }
    if(g->count>=(int)SDL_arraysize(g->files)) return fail(c,"Too many dependencies in this pack.");
    g->files[g->count++]=p;
    return true;
}
static bool dependencies(Context *c,Graph *g,cJSON *release,bool cf) {
    cJSON *d;
    each(d,item(release,"dependencies")) {
        Project dep={.curse=cf};
        if(cf) {
            if(number(d,"relationType")!=3) continue;
            SDL_snprintf(dep.id,sizeof dep.id,"%d",number(d,"modId"));
        } else {
            if(strcmp(field(d,"dependency_type"),"required")) continue;
            copy_to(dep.id,field(d,"project_id"));
            copy_to(dep.file,field(d,"version_id"));
            if(!*dep.id && token(dep.file)) {
                cJSON *v=api(c,MR "/version/%s",dep.file);
                copy_to(dep.id,field(v,"project_id"));
                cJSON_Delete(v);
            }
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
        int category=6;
        if(p->curse && !curse_distribution(c,p->id,&category)) return false;
        cJSON *v=match_file(c,p);
        if(!v) return fail(c,"No compatible file for %s. Change version or remove it.",p->name);
        cJSON *file=p->curse?v:primary_file(v,false);
        const char *name=field(file,p->curse?"fileName":"filename");
        const char *url=field(file,p->curse?"downloadUrl":"url");
        bool resource=p->curse && j->plan.pack && (category==12 || category==6552);
        const char *folder=resource?(category==12?"resourcepacks":"shaderpacks"):"mods";
        bool ok=true;
        if(!*url) ok=fail(c,"Third-party downloads blocked for %s. Choose another mod.",p->name);
        else if(!safe_path(name) || strchr(name,'/') || !ends_with(name,resource?".zip":".jar") || !*file_hash(file,p->curse))
            ok=fail(c,"Invalid or unverifiable mod file for %s.",p->name);
        if(ok) ok=dependencies(c,g,v,p->curse);
        if(ok && install) {
            char path[2048],relative[800];
            SDL_snprintf(relative,sizeof relative,"%s/%s",folder,name);
            ok=destination(c,relative,path) && download(c,url,path,file_hash(file,p->curse));
        }
        cJSON_Delete(v);
        if(!ok) return false;
        if(i<j->plan.count) j->plan.mods[i]=*p;
    }
    j->dependencies=g->count-roots;
    return true;
}
