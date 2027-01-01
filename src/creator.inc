#include "catalog.h"

enum CreatorPage { CHOOSE_SOURCE, SETUP_INSTANCE, BROWSE_MODS, BROWSE_PACKS, PACK_RELEASES, MANAGE_MODS };
enum {
    GO_BACK=1,DISMISS,FROM_SCRATCH,FROM_PACK,EDIT_NAME,EDIT_QUERY,DO_SEARCH,
    SOURCE_MR,REVIEW_MODS,CREATE_NOW,SCROLL_UP,SCROLL_DOWN,RETRY_JOB,
    PREV_BATCH,NEXT_BATCH,LOADERS=30,RESULT_ROW=50
};
enum { VISIBLE_ROWS=5 };
static struct {
    bool open,review,valid,adding,select_all,more;
    enum CreatorPage page;
    char dir[40];
    bool managed_pack;
    char mod_filter[120];
    int visible_files[VISIBLE_ROWS];
    int file_count,confirm;
    InstancePlan plan;
    int first,count,editing,dependencies,last_job;
    Project list[MAX_RESULTS];
    SDL_Texture *icons[MAX_RESULTS];
    Uint64 search_at;
    bool append;
    char message[256],game_filter[120];
} creator;
static SDL_Thread *catalog_thread;
static CatalogJob catalog_job;
static bool searching(void) { return catalog_thread && catalog_job.action==FIND_PROJECTS; }
static bool browsing(void) {
    return creator.page==BROWSE_MODS || creator.page==BROWSE_PACKS;
}
static void release_icons(void) {
    for(int i=0;i<MAX_RESULTS;i++) {
        SDL_DestroyTexture(creator.icons[i]);
        creator.icons[i]=NULL;
    }
}
static void discard_thumbnails(void) {
    for(size_t i=0;i<SDL_arraysize(catalog_job.icons);i++) {
        SDL_DestroySurface(catalog_job.icons[i]);
        catalog_job.icons[i]=NULL;
    }
}

static void clear_installed(void);
static void shutdown_creator(void) {
    if(catalog_thread) {
        SDL_SetAtomicInt(&catalog_job.cancel,1);
        SDL_WaitThread(catalog_thread,NULL);
        catalog_thread=NULL;
    }
    release_icons();
    discard_thumbnails();
    clear_installed();
    free_catalog_icons();
}
static void edit_creator(int id) {
    creator.editing=id;
    creator.select_all=false;
    if(id) SDL_StartTextInput(host);
    else SDL_StopTextInput(host);
}
void new_instance(void) {
    if(catalog_thread) return;
    SDL_zero(creator);
    creator.open=true;
    host=SDL_GetRenderWindow(canvas);
    dismiss_play_controls();
    nhits=down=0;
}
static void close_creator(void) {
    if(catalog_thread) SDL_SetAtomicInt(&catalog_job.cancel,1);
    edit_creator(0);
    clear_installed();
    creator.open=false;
    creator.search_at=0;
    release_icons();
    SDL_zero(creator.list);
    down=nhits=0;
}
static void creator_page(enum CreatorPage page) {
    release_icons();
    creator.search_at=0;
    creator.append=false;
    edit_creator(0);
    creator.page=page;
    creator.first=creator.count=0;
    creator.plan.offset=0;
    creator.review=false;
    creator.more=false;
    creator.message[0]=0;
    creator.last_job=-1;
    nhits=0;
}
static void start_catalog(int action_id) {
    if(catalog_thread) return;
    if(action_id!=FIND_PROJECTS) edit_creator(0);
    creator.message[0]=0;
    creator.last_job=action_id;
    SDL_zero(catalog_job);
    catalog_job.plan=creator.plan;
    SDL_strlcpy(catalog_job.target,creator.dir,sizeof catalog_job.target);
    catalog_job.action=action_id;
    if((action_id==FIND_PROJECTS && !creator.append) || action_id==LIST_GAMES || action_id==LIST_RELEASES) {
        release_icons();
        creator.first=creator.count=0;
        creator.more=false;
    }
    catalog_thread=SDL_CreateThread(run_catalog,"Instance catalog",&catalog_job);
    if(!catalog_thread) {
        if(creator.adding) creator.plan.count--;
        creator.adding=false;
        SDL_strlcpy(creator.message,"Could not start the download worker.",sizeof creator.message);
    }
    nhits=0;
}
static void queue_search(int delay) {
    if(searching()) SDL_SetAtomicInt(&catalog_job.cancel,1);
    release_icons();
    creator.first=creator.count=creator.plan.offset=0;
    creator.review=creator.more=creator.append=false;
    creator.message[0]=0;
    creator.search_at=SDL_GetTicks()+delay+1;
    nhits=0;
}
static const Uint32 card_fill=0x211f2b,card_edge=0x514c5d,card_ink=0xedeaf7,card_dim=0xafaaba;
static void creator_button(int id,SettingsIcon icon,const char *text,float x,float cy,float width,enum ButtonStyle style) {
    SDL_FRect b=aligned((SDL_FRect){x,cy-17,width,34});
    bool hot=hitbox(id,b.x,b.y,b.w,b.h);
    bool pressed=hot && id==down;
    Uint32 fg=id?ink:muted;
    if(style==PRIMARY && id) {
        Uint32 fill=pressed?mix_rgb(accent,0x15141d,.12f):hot?mix_rgb(accent,0xffffff,.22f):accent;
        box(b.x,b.y,b.w,b.h,fill);
        fg=0x120e18;
    } else if(style==OUTLINE) {
        instance_panel(b,hot?0x898395:card_edge,pressed?0x15141d:hot?0x34313e:card_fill,false);
    } else if(hot) box(b.x,b.y,b.w,b.h,0x34313e);
    else if(id) fg=body;
    float label_w=instance_width(text,15);
    float gap=icon==IC_NONE?0:label_w?22:16;
    float start=snap(b.x+(b.w-label_w-gap)/2);
    if(gap) mark(icon,start,snap(cy),16,fg);
    instance_text(text,start+gap,cy,15,fg,b.w-gap,TEXT_LEFT);
}
static void project_label(const char *text,float x,float y,int size,Uint32 color,float width) {
    instance_text(text,x,y,size,color,width,TEXT_LEFT);
}
static void creator_right(const char *text,float right,float y,int size,Uint32 color) {
    float width=instance_width(text,size);
    project_label(text,right-width,y,size,color,width);
}
#include "manage.inc"
static void back_creator(void);
static bool poll_creator(void) {
    if(poll_installed()) return true;
    if(!catalog_thread && creator.search_at && SDL_GetTicks()>=creator.search_at) {
        creator.search_at=0;
        start_catalog(FIND_PROJECTS);
        return true;
    }
    if(!catalog_thread || !SDL_GetAtomicInt(&catalog_job.done)) return false;
    int result=0;
    SDL_WaitThread(catalog_thread,&result);
    catalog_thread=NULL;
    if(catalog_job.action==FIND_PROJECTS) {
        bool stale=!creator.open || creator.search_at || SDL_GetAtomicInt(&catalog_job.cancel);
        if(!stale && !result) {
            int base=creator.count;
            for(int i=0;i<catalog_job.count && creator.count<MAX_RESULTS;i++) {
                int k=creator.count++;
                creator.list[k]=catalog_job.results[i];
                if(catalog_job.icons[i]) creator.icons[k]=SDL_CreateTextureFromSurface(canvas,catalog_job.icons[i]);
            }
            creator.more=catalog_job.more && creator.count<MAX_RESULTS;
            if(creator.append && creator.count>base) creator.first=SDL_max(0,base-2);
            if(catalog_job.unavailable) SDL_strlcpy(creator.message,"Some files are unavailable or missing hashes.",sizeof creator.message);
        } else if(!stale) {
            if(creator.append) creator.plan.offset-=10;
            SDL_strlcpy(creator.message,catalog_job.error,sizeof creator.message);
        }
        discard_thumbnails();
        SDL_zero(catalog_job);
        creator.append=false;
        if(stale && creator.open && creator.page==SETUP_INSTANCE) start_catalog(LIST_GAMES);
        nhits=0;
        return true;
    }
    if(!result && catalog_job.action==DELETE_PROFILE) {
        if(!strcmp(prefs.instance_id,catalog_job.target)) {
            prefs.instance_id[0]=0;
            save_settings(&prefs);
        }
        refresh_instances(creator.managed_pack);
        close_creator();
        return true;
    }
    if(!result && catalog_job.action==ADD_MODS && creator.open) {
        show_installed();
        return true;
    }
    if(!result && catalog_job.action==INSTALL_INSTANCE) {
        refresh_instances(catalog_job.plan.pack);
        if(creator.open) close_creator();
        return true;
    }
    if(!creator.open) return true;
    if(SDL_GetAtomicInt(&catalog_job.cancel)) {
        if(creator.adding) creator.plan.count--;
        creator.adding=false;
        back_creator();
        return true;
    }
    if(result) {
        SDL_strlcpy(creator.message,catalog_job.error,sizeof creator.message);
        if(creator.adding) creator.plan.count--;
    } else if(catalog_job.action==CHECK_MODS) {
        creator.plan=catalog_job.plan;
        creator.dependencies=catalog_job.dependencies;
        creator.valid=true;
    } else {
        creator.more=catalog_job.more;
        creator.count=catalog_job.count;
        SDL_memcpy(creator.list,catalog_job.results,catalog_job.count*sizeof(Project));
        if(catalog_job.unavailable) SDL_strlcpy(creator.message,"Some files are unavailable or missing hashes.",sizeof creator.message);
        if(catalog_job.action==LIST_GAMES && !*creator.plan.name) edit_creator(EDIT_NAME);
    }
    creator.adding=false;
    nhits=0;
    return true;
}
static int chosen_mod(Project *p) {
    for(int i=0;i<creator.plan.count;i++) {
        Project *mod=&creator.plan.mods[i];
        if(!SDL_strcmp(p->id,mod->id)) return i;
    }
    return -1;
}
static void choose_game(Project *row) {
    InstancePlan *p=&creator.plan;
    if(!*p->name || strspn(p->name," ")==SDL_strlen(p->name)) {
        SDL_strlcpy(creator.message,"Give this instance a name first.",sizeof creator.message);
        edit_creator(EDIT_NAME);
        return;
    }
    SDL_strlcpy(p->game,row->game,sizeof p->game);
    creator_page(BROWSE_MODS);
    creator.valid=p->count==0;
    creator.dependencies=0;
    if(p->count) {
        for(int i=0;i<p->count;i++) p->mods[i].file[0]=0;
        creator.review=true;
        start_catalog(CHECK_MODS);
    } else {
        edit_creator(EDIT_QUERY);
        queue_search(0);
    }
}
static void choose_row(int i) {
    InstancePlan *p=&creator.plan;
    Project *row=creator.review?&p->mods[i]:&creator.list[i];
    switch(creator.page) {
    case SETUP_INSTANCE: choose_game(row); break;
    case BROWSE_PACKS:
        p->release=*row;
        SDL_strlcpy(p->name,row->name,sizeof p->name);
        creator_page(PACK_RELEASES);
        start_catalog(LIST_RELEASES);
        break;
    case PACK_RELEASES:
        p->release=*row;
        p->loader=row->loader;
        SDL_strlcpy(p->game,row->game,sizeof p->game);
        creator.message[0]=0;
        break;
    case BROWSE_MODS: {
        int selected=chosen_mod(row);
        if(selected>=0) {
            SDL_memmove(&p->mods[selected],&p->mods[selected+1],(p->count-selected-1)*sizeof(Project));
            p->count--;
            if(creator.review) creator.first=0;
            creator.valid=p->count==0;
            creator.dependencies=0;
            creator.message[0]=0;
            if(p->count) start_catalog(CHECK_MODS);
        } else if(p->count<MAX_MODS) {
            p->mods[p->count++]=*row;
            creator.adding=true;
            start_catalog(CHECK_MODS);
        } else SDL_strlcpy(creator.message,"Selection full. Remove a mod first.",sizeof creator.message);
        break;
    }
    default: break;
    }
}
static void back_creator(void) {
    if(searching()) SDL_SetAtomicInt(&catalog_job.cancel,1);
    else if(catalog_thread) {
        SDL_SetAtomicInt(&catalog_job.cancel,1);
        return;
    }
    if(*creator.dir) {
        if(creator.page==MANAGE_MODS) {
            if(creator.confirm) creator.confirm=0;
            else close_creator();
        } else show_installed();
        return;
    }
    if(creator.page==BROWSE_MODS) {
        creator_page(SETUP_INSTANCE);
        if(!catalog_thread) start_catalog(LIST_GAMES);
    } else if(creator.page==PACK_RELEASES) {
        creator_page(BROWSE_PACKS);
        start_catalog(FIND_PROJECTS);
    } else {
        SDL_zero(creator.plan);
        creator.game_filter[0]=0;
        creator_page(CHOOSE_SOURCE);
    }
}
static void activate_creator(int id) {
    InstancePlan *p=&creator.plan;
    if(catalog_thread && catalog_job.action==DELETE_PROFILE) return;
    if(id==DISMISS) { close_creator(); return; }
    if(id==GO_BACK) { back_creator(); return; }
    if(catalog_thread && !searching()) return;
    if(creator.page==MANAGE_MODS) {
        manage_action(id);
        return;
    }
    if(id==EDIT_NAME || id==EDIT_QUERY) { edit_creator(id); return; }
    if((searching() || creator.search_at) && id!=SOURCE_MR && id!=DO_SEARCH) return;
    edit_creator(0);
    if(id>=RESULT_ROW && id<RESULT_ROW+MAX_RESULTS) {
        int i=id-RESULT_ROW;
        if(i<(creator.review?p->count:creator.count)) choose_row(i);
    } else if(id>=LOADERS && id<LOADERS+LOADER_COUNT) {
        p->loader=id-LOADERS;
        start_catalog(LIST_GAMES);
    } else switch(id) {
    case FROM_SCRATCH:
        creator_page(SETUP_INSTANCE);
        start_catalog(LIST_GAMES);
        break;
    case FROM_PACK:
        p->pack=true;
        creator_page(BROWSE_PACKS);
        edit_creator(EDIT_QUERY);
        queue_search(0);
        break;
    case SOURCE_MR:
        if(searching()) SDL_SetAtomicInt(&catalog_job.cancel,1);
        creator_page(creator.page);
        edit_creator(EDIT_QUERY);
        queue_search(0);
        break;
    case DO_SEARCH:
        queue_search(0);
        break;
    case REVIEW_MODS:
        creator.first=0;
        creator.review=!creator.review;
        if(!creator.review && !creator.count) queue_search(0);
        break;
    case CREATE_NOW: start_catalog(*creator.dir?ADD_MODS:INSTALL_INSTANCE); break;
    case RETRY_JOB: start_catalog(creator.last_job); break;
    case PREV_BATCH: case NEXT_BATCH: {
        bool releases=creator.page==PACK_RELEASES;
        creator.append=!releases && id==NEXT_BATCH;
        p->offset+=(id==NEXT_BATCH?1:-1)*(releases?50:10);
        if(releases) p->release.file[0]=0;
        start_catalog(releases?LIST_RELEASES:FIND_PROJECTS);
        break;
    }
    case SCROLL_UP: creator.first=SDL_max(0,creator.first-(browsing()?3:VISIBLE_ROWS)); break;
    case SCROLL_DOWN: creator.first+=browsing()?3:VISIBLE_ROWS; break;
    }
}
static char *creator_input(void) {
    if(creator.page==MANAGE_MODS) return creator.mod_filter;
    if(creator.editing==EDIT_NAME) return creator.plan.name;
    return creator.page==SETUP_INSTANCE?creator.game_filter:creator.plan.query;
}
static void type_creator(const char *text) {
    char *s=creator_input();
    if(creator.select_all) s[0]=0;
    creator.select_all=false;
    size_t n=SDL_strlen(s);
    while(*text) {
        const char *start=text;
        Uint32 ch=SDL_StepUTF8(&text,NULL);
        size_t bytes=(size_t)(text-start);
        if(n+bytes>=sizeof creator.plan.name) break;
        if(ch>=32 && ch!=127) {
            SDL_memcpy(s+n,start,bytes);
            n+=bytes;
        }
    }
    s[n]=0;
    if(creator.editing==EDIT_NAME && n && creator.count) creator.message[0]=0;
    if(browsing()) queue_search(300);
    creator.first=0;
}
static bool creator_event(SDL_Window *w,const SDL_Event *e) {
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) { down=0; edit_creator(0); }
    if(e->type==SDL_EVENT_MOUSE_WHEEL) {
        if(!catalog_thread && !creator.confirm) {
            down=0;
            float delta=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
            if(delta<0 && browsing() && !creator.review && creator.more && creator.first+3>=creator.count)
                activate_creator(NEXT_BATCH);
            else creator.first=SDL_max(0,creator.first-(int)SDL_roundf(delta));
        }
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        if(e->button.button!=SDL_BUTTON_LEFT) return true;
        int target=unit>0?target_at(e->button.x,e->button.y):0;
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) down=target;
        else {
            if(down==target) activate_creator(target);
            down=0;
        }
        return true;
    }
    if(e->type==SDL_EVENT_TEXT_INPUT) {
        if(creator.editing) type_creator(e->text.text);
        return true;
    }
    if(e->type!=SDL_EVENT_KEY_DOWN) return false;
    SDL_Keycode key=e->key.key;
    if(creator.page==MANAGE_MODS && !creator.confirm && !catalog_thread &&
       (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && key==SDLK_F) {
        edit_creator(EDIT_QUERY);
        creator.select_all=true;
    } else if(key==SDLK_ESCAPE && creator.page==MANAGE_MODS && creator.editing && *creator.mod_filter) {
        creator.mod_filter[0]=0;
        creator.select_all=false;
        creator.first=0;
    } else if(key==SDLK_ESCAPE) activate_creator(DISMISS);
    else if(creator.editing) {
        char *s=creator_input();
        bool ctrl=(e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))!=0;
        if(key==SDLK_RETURN || key==SDLK_KP_ENTER) {
            if(creator.page==MANAGE_MODS) edit_creator(0);
            else if(creator.page==SETUP_INSTANCE) edit_creator(EDIT_QUERY);
            else activate_creator(DO_SEARCH);
        } else if(key==SDLK_BACKSPACE) {
            size_t n=creator.select_all?0:SDL_strlen(s);
            if(n) { n--; while(n && (s[n]&0xc0)==0x80) n--; }
            s[n]=0;
            if(browsing()) queue_search(300);
            creator.select_all=false;
            creator.first=0;
        } else if(ctrl && key==SDLK_A) creator.select_all=true;
        else if(ctrl && key==SDLK_V) {
            char *text=SDL_GetClipboardText();
            if(text) type_creator(text);
            SDL_free(text);
        }
    }
    return true;
}
#include "creator_view.inc"
