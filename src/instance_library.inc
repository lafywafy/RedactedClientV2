enum { LIBRARY_PAGE=9 };
static struct {
    LocalInstance *entries;
    int count,first,down,visible[LIBRARY_PAGE];
    SDL_FRect bounds[LIBRARY_PAGE];
    bool loaded,more;
} library;

static void clear_library(void) {
    SDL_free(library.entries);
    SDL_zero(library);
}
void refresh_instances(bool pack) {
    clear_library();
    instances.tab=pack?INST_MODPACK:INST_CUSTOM;
    instances.filter[0]=0;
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
            SDL_strlcpy(entry->loader,loader,sizeof entry->loader);
            entry->pack=cJSON_IsTrue(cJSON_GetObjectItem(profile,"pack"));
            SDL_snprintf(entry->description,sizeof entry->description,"%s   /   %s  %s",entry->pack?"Modpack":"Custom",loader,game);
        }
    }
    cJSON_Delete(profile);
    return SDL_ENUM_CONTINUE;
}

int local_instance_count(void) {
    if(!library.loaded && *data_root) {
        char dir[1200];
        SDL_snprintf(dir,sizeof dir,"%sinstances",data_root);
        SDL_EnumerateDirectory(dir,read_instance,NULL);
        library.loaded=true;
    }
    return library.count;
}
const LocalInstance *local_instance(int index) {
    return index>=0 && index<library.count?&library.entries[index]:NULL;
}

static void select_local(const LocalInstance *entry) {
    select_local_instance(entry->dir,entry->game,entry->name);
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
    float d=SDL_GetWindowPixelDensity(instances.window);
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
                if(can_select_version() && e->button.button==SDL_BUTTON_LEFT) select_version(-index-1);
                library.down=0;
                return true;
            }
            LocalInstance *entry=&library.entries[index-1];
            if(e->button.button==SDL_BUTTON_LEFT) {
                library.down=0;
                if(can_select_version()) {
                    select_local(entry);
                    save_settings(&prefs);
                }
                return true;
            }
            manage_instance(entry->dir,entry->name,entry->game,entry->loader,entry->pack);
        }
        library.down=0;
    }
    return target!=0;
}
