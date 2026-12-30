typedef struct {
    char dir[40],name[120],game[32],description[128];
    bool pack;
} LocalInstance;
enum { LIBRARY_PAGE=9 };
static struct {
    LocalInstance *entries;
    int count,first,down,visible[LIBRARY_PAGE];
    SDL_FRect bounds[LIBRARY_PAGE];
    SDL_Texture *title[LIBRARY_PAGE],*detail[LIBRARY_PAGE];
    bool loaded,more;
} library;

static void clear_library(void) {
    for(int i=0;i<LIBRARY_PAGE;i++) {
        SDL_DestroyTexture(library.title[i]);
        SDL_DestroyTexture(library.detail[i]);
    }
    SDL_free(library.entries);
    SDL_zero(library);
}
void refresh_instances(bool pack) {
    clear_library();
    instances.tab=pack?INST_MODPACK:INST_CUSTOM;
    instances.filter[0]=0;
    instances.dirty=true;
}
static SDL_EnumerationResult SDLCALL read_instance(void *unused,const char *dir,const char *file) {
    if(strlen(file)!=29 || strncmp(file,"user-",5) || strspn(file+5,"0123456789abcdef")!=24)
        return SDL_ENUM_CONTINUE;
    char path[1300];
    SDL_snprintf(path,sizeof path,"%s%s/instance.json",dir,file);
    char *raw=SDL_LoadFile(path,NULL);
    if(!raw) return SDL_ENUM_CONTINUE;
    cJSON *profile=cJSON_Parse(raw);
    SDL_free(raw);
    const char *name=cJSON_GetStringValue(cJSON_GetObjectItem(profile,"name"));
    const char *game=cJSON_GetStringValue(cJSON_GetObjectItem(profile,"minecraft"));
    const char *loader=cJSON_GetStringValue(cJSON_GetObjectItem(profile,"loader"));
    if(name && *name && game && *game && strlen(game)<32 && loader) {
        LocalInstance *entries=SDL_realloc(library.entries,(library.count+1)*sizeof *entries);
        if(entries) {
            library.entries=entries;
            LocalInstance *entry=&entries[library.count++];
            SDL_strlcpy(entry->dir,file,sizeof entry->dir);
            SDL_strlcpy(entry->name,name,sizeof entry->name);
            SDL_strlcpy(entry->game,game,sizeof entry->game);
            entry->pack=cJSON_IsTrue(cJSON_GetObjectItem(profile,"pack"));
            SDL_snprintf(entry->description,sizeof entry->description,"%s   /   %s  %s",entry->pack?"Modpack":"Custom",loader,game);
        }
    }
    cJSON_Delete(profile);
    return SDL_ENUM_CONTINUE;
}

static void select_local(LocalInstance *entry) {
    SDL_strlcpy(prefs.instance_id,entry->dir,sizeof prefs.instance_id);
    SDL_strlcpy(instance_game,entry->game,sizeof instance_game);
    SDL_strlcpy(instance_name,entry->name,sizeof instance_name);
    SDL_DestroyTexture(instance_label);
    instance_label=NULL;
}
void restore_instance(void) {
    clear_library();
    if(!*prefs.instance_id) return;
    char dir[1200];
    SDL_snprintf(dir,sizeof dir,"%sinstances/",data_root);
    read_instance(NULL,dir,prefs.instance_id);
    if(library.count) {
        select_local(&library.entries[0]);
        instances.tab=library.entries[0].pack?INST_MODPACK:INST_CUSTOM;
    } else prefs.instance_id[0]=0;
    clear_library();
}
static bool library_event(const SDL_Event *e) {
    if(e->type==SDL_EVENT_MOUSE_WHEEL) {
        float delta=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
        if(delta<0 && library.more) library.first+=3;
        else if(delta>0 && library.first) library.first-=3;
        else return false;
        return true;
    }
    if((e->type!=SDL_EVENT_MOUSE_BUTTON_DOWN && e->type!=SDL_EVENT_MOUSE_BUTTON_UP) ||
        (e->button.button!=SDL_BUTTON_LEFT && e->button.button!=SDL_BUTTON_RIGHT)) return false;
    float d=SDL_GetWindowPixelDensity(window);
    SDL_FPoint point={e->button.x*d,e->button.y*d};
    int target=0;
    for(int i=0;i<LIBRARY_PAGE;i++)
        if(SDL_PointInRectFloat(&point,&library.bounds[i])) target=i+1;
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        library.down=target;
        if(target) blur_instances();
    } else {
        if(target && target==library.down) {
            int index=library.visible[target-1];
            if(index<0) {
                if(!*activity && e->button.button==SDL_BUTTON_LEFT) select_version(-index-1);
                library.down=0;
                return true;
            }
            LocalInstance *entry=&library.entries[index-1];
            if(e->button.button==SDL_BUTTON_LEFT) {
                library.down=0;
                if(!*activity) {
                    select_local(entry);
                    save_settings(&prefs);
                }
                return true;
            }
            char path[1300],url[4000];
            SDL_snprintf(path,sizeof path,"%sinstances/%s/.minecraft",data_root,entry->dir);
            int n=SDL_snprintf(url,sizeof url,"file://%s",path[0]=='/'?"":"/");
            for(const unsigned char *p=(unsigned char *)path;*p;p++) {
                if(*p=='\\') url[n++]='/';
                else if(SDL_isalnum(*p) || strchr(":/-._",*p)) url[n++]=*p;
                else n+=SDL_snprintf(url+n,sizeof url-n,"%%%02X",*p);
            }
            url[n]=0;
            SDL_OpenURL(url);
        }
        library.down=0;
    }
    return target!=0;
}
static void instance_box(SDL_Renderer *r,SDL_FRect b,float edge,bool active,bool hot);
static void draw_library(SDL_Renderer *r,float left,int y,float u,float edge) {
    if(!library.loaded && *data_root) {
        char dir[1200];
        SDL_snprintf(dir,sizeof dir,"%sinstances",data_root);
        SDL_EnumerateDirectory(dir,read_instance,NULL);
        library.loaded=true;
    }
    SDL_zero(library.bounds);
    library.more=false;
    float mx,my,d=SDL_GetWindowPixelDensity(window);
    SDL_GetMouseState(&mx,&my);
    int matched=0;
    int builtins=(int)SDL_arraysize(versions);
    for(int i=*instances.filter?-builtins:0;i<library.count;i++) {
        LocalInstance builtin={0};
        LocalInstance *entry=&builtin;
        int version=i+builtins;
        if(i<0) {
            SDL_snprintf(builtin.name,sizeof builtin.name,"Redacted Client %s",versions[version]);
            SDL_strlcpy(builtin.description,"Redacted",sizeof builtin.description);
        } else entry=&library.entries[i];
        if(*instances.filter) {
            if(!SDL_strcasestr(entry->name,instances.filter) && !SDL_strcasestr(entry->description,instances.filter)) continue;
        } else if(entry->pack!=(instances.tab==INST_MODPACK)) continue;
        int k=matched++-library.first;
        if(k<0) continue;
        if(k>=LIBRARY_PAGE) { library.more=true; break; }
        int index=i<0?-version-1:i+1;
        if(library.visible[k]!=index) {
            SDL_DestroyTexture(library.title[k]);
            SDL_DestroyTexture(library.detail[k]);
            library.title[k]=label(r,instances.font,entry->name);
            library.detail[k]=label(r,instances.font,entry->description);
            library.visible[k]=index;
        }
        SDL_FRect b={left+(k%3)*344*u,y+(194+(k/3)*99)*u,328*u,84*u};
        library.bounds[k]=b;
        bool hot=SDL_PointInRectFloat(&(SDL_FPoint){mx*d,my*d},&b);
        bool active=i<0?(!*prefs.instance_id && prefs.version_index==version):!strcmp(entry->dir,prefs.instance_id);
        instance_box(r,b,edge,active,hot);
        if(active) block(r,b.x,b.y+b.h-4*u,b.w,4*u,0xff3544,255);
        SDL_Texture *title=library.title[k],*detail=library.detail[k];
        if(title) text_left(r,title,b.x+18*u,b.y+28*u,SDL_min(.56f,292.f/title->w)*u,false);
        if(detail) text_left(r,detail,b.x+18*u,b.y+56*u,.39f*u,true);
    }
    if(!matched && *instances.filter) centered(r,instances.empty,left+510*u,y+245*u,.55f*u);
}
