static bool instance_root(const char *id,char *path) {
    if(!*data_root || strlen(id)!=29 || strncmp(id,"user-",5) || strspn(id+5,"0123456789abcdef")!=24) return false;
    SDL_snprintf(path,1200,"%sinstances",data_root);
    if(!ordinary(path)) return false;
    SDL_snprintf(path,1200,"%sinstances/%s",data_root,id);
    return ordinary(path);
}

bool managed_directory(const char *id,bool create) {
    char path[1200];
    if(!instance_root(id,path)) return false;
    SDL_strlcat(path,"/.minecraft",sizeof path);
    if(!ordinary(path)) return false;
    SDL_strlcat(path,"/mods",sizeof path);
    if(create && !SDL_CreateDirectory(path)) return false;
    return ordinary(path);
}

// Check the whole tree for links before deleting anything. Keep the profile
// until its contents are gone so a locked file can be retried from Versions.
typedef struct { bool erase; const char *profile; } DeletePass;
static SDL_EnumerationResult SDLCALL visit_profile(void *data,const char *dir,const char *name) {
    DeletePass *pass=data;
    char path[2048];
    SDL_PathInfo info;
    if(SDL_snprintf(path,sizeof path,"%s%s",dir,name)>=(int)sizeof path ||
        !ordinary(path) || !SDL_GetPathInfo(path,&info)) return SDL_ENUM_FAILURE;
    if(strlen(path)==strlen(pass->profile) && !strcmp(name,"instance.json")) return SDL_ENUM_CONTINUE;
    if(info.type==SDL_PATHTYPE_DIRECTORY) {
        if(!SDL_EnumerateDirectory(path,visit_profile,pass)) return SDL_ENUM_FAILURE;
    } else if(info.type!=SDL_PATHTYPE_FILE) return SDL_ENUM_FAILURE;
    if(pass->erase && !SDL_RemovePath(path)) return SDL_ENUM_FAILURE;
    return SDL_ENUM_CONTINUE;
}
static bool delete_profile(Context *c) {
    char root[1200],profile[1300];
    if(!instance_root(c->job->target,root)) return fail(c,"Cannot access this instance.");
    SDL_snprintf(profile,sizeof profile,"%s/instance.json",root);
    DeletePass pass={false,profile};
    if(!ordinary(profile) || !SDL_EnumerateDirectory(root,visit_profile,&pass))
        return fail(c,"Check this instance for links or inaccessible files.");
    pass.erase=true;
    if(!SDL_EnumerateDirectory(root,visit_profile,&pass) || !SDL_RemovePath(profile) || !SDL_RemovePath(root))
        return fail(c,"Deletion incomplete. Close open files and retry.");
    return true;
}

static bool identical_files(const char *a,const char *b) {
    SDL_IOStream *left=SDL_IOFromFile(a,"rb"),*right=SDL_IOFromFile(b,"rb");
    bool equal=false;
    char first[16384],second[16384];
    while(left && right) {
        size_t n=SDL_ReadIO(left,first,sizeof first);
        if(n!=SDL_ReadIO(right,second,sizeof second) || memcmp(first,second,n)) break;
        if(!n) {
            equal=SDL_GetIOStatus(left)==SDL_IO_STATUS_EOF && SDL_GetIOStatus(right)==SDL_IO_STATUS_EOF;
            break;
        }
    }
    if(left) SDL_CloseIO(left);
    if(right) SDL_CloseIO(right);
    return equal;
}
static bool publish_mods(Context *c) {
    char path[1400],src[2048],dst[2048],disabled[2060];
    if(!managed_directory(c->job->target,false)) return fail(c,"Cannot access mods folder.");
    SDL_snprintf(path,sizeof path,"%s/mods",c->game);
    int count=0;
    char **files=SDL_GlobDirectory(path,"*",0,&count);
    if(!files || !count) {
        SDL_free(files);
        return fail(c,"No mod files downloaded.");
    }
    int moved=0;
    for(int i=0;i<count;i++) {
        SDL_PathInfo info;
        SDL_snprintf(src,sizeof src,"%s/%s",path,files[i]);
        SDL_snprintf(dst,sizeof dst,"%sinstances/%s/.minecraft/mods/%s",data_root,c->job->target,files[i]);
        SDL_snprintf(disabled,sizeof disabled,"%s.disabled",dst);
        if(SDL_GetPathInfo(disabled,&info)) {
            fail(c,"Enable or remove the disabled copy of %s first.",files[i]);
            break;
        }
        if(SDL_GetPathInfo(dst,&info)) {
            if(ordinary(dst) && identical_files(src,dst)) continue;
            fail(c,"A different file already exists at %s.",files[i]);
            break;
        }
        if(SDL_GetAtomicInt(&c->job->cancel) || !SDL_RenamePath(src,dst)) {
            fail(c,"Could not finish installing mods.");
            break;
        }
        files[moved++]=files[i];
    }
    if(*c->job->error) {
        for(int i=0;i<moved;i++) {
            SDL_snprintf(dst,sizeof dst,"%sinstances/%s/.minecraft/mods/%s",data_root,c->job->target,files[i]);
            if(!SDL_RemovePath(dst)) copy_to(c->job->error,"Some files could not be rolled back. Check the mods folder.");
        }
    }
    SDL_free(files);
    return !*c->job->error;
}
static bool add_mods(Context *c,Graph *graph) {
    if(!managed_directory(c->job->target,false)) return fail(c,"Cannot access mods folder.");
    unsigned char random[12];
    if(RAND_bytes(random,sizeof random)!=1) return false;
    char id[25];
    for(size_t i=0;i<sizeof random;i++) SDL_snprintf(id+i*2,3,"%02x",random[i]);
    SDL_snprintf(c->stage,sizeof c->stage,"%sinstances/.adding-%s",data_root,id);
    copy_to(c->game,c->stage);
    SDL_PathInfo info;
    if(SDL_GetPathInfo(c->stage,&info) || !SDL_CreateDirectory(c->stage)) return fail(c,"Cannot stage mods.");
    bool ok=resolve(c,graph,true) && publish_mods(c);
    SDL_EnumerateDirectory(c->stage,discard_entry,NULL);
    SDL_RemovePath(c->stage);
    return ok;
}
