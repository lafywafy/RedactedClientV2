static void open_game_folder(void) {
    char path[1300],url[4000];
    SDL_snprintf(path,sizeof path,"%sinstances/%s/.minecraft",data_root,creator.dir);
    int n=SDL_snprintf(url,sizeof url,"file://%s",path[0]=='/'?"":"/");
    for(const unsigned char *p=(unsigned char *)path;*p;p++) {
        if(*p=='\\') url[n++]='/';
        else if(SDL_isalnum(*p) || strchr(":/-._",*p)) url[n++]=*p;
        else n+=SDL_snprintf(url+n,sizeof url-n,"%%%02X",*p);
    }
    url[n]=0;
    SDL_OpenURL(url);
}

enum { OPEN_GAME=600, RELOAD_FILES, FIND_MODS, DELETE_GAME, CONFIRM_CHANGE,
       CANCEL_CHANGE, CLEAR_MOD_FILTER, TOGGLE_FILE, REMOVE_FILE=TOGGLE_FILE+VISIBLE_ROWS };

static bool disabled_mod(const char *file) {
    size_t n=SDL_strlen(file);
    return n>13 && !SDL_strcasecmp(file+n-13,".jar.disabled");
}
static void mods_path(char *path) {
    SDL_snprintf(path,1200,"%sinstances/%s/.minecraft/mods",data_root,creator.dir);
}
typedef struct {
    char filename[1034];
    ModInfo info;
    SDL_Texture *texture;
} InstalledMod;
static struct {
    InstalledMod *mods;
    bool available;
    SDL_Thread *thread;
    SDL_AtomicInt cancel,done;
} installed;

static int SDLCALL compare_mods(const void *a,const void *b) {
    const InstalledMod *left_mod=a,*right_mod=b;
    int by_name=SDL_strcasecmp(left_mod->info.name,right_mod->info.name);
    return by_name?by_name:SDL_strcasecmp(left_mod->filename,right_mod->filename);
}
static void stop_reading_mods(void) {
    if(installed.thread) {
        SDL_SetAtomicInt(&installed.cancel,1);
        SDL_WaitThread(installed.thread,NULL);
        installed.thread=NULL;
    }
}
static void clear_installed(void) {
    stop_reading_mods();
    if(installed.mods) {
        for(int i=0;i<creator.file_count;i++) {
            SDL_DestroyTexture(installed.mods[i].texture);
            SDL_DestroySurface(installed.mods[i].info.icon);
        }
    }
    SDL_free(installed.mods);
    SDL_zero(installed);
    creator.file_count=0;
}
static void fallback_name(ModInfo *info,const char *filename) {
    size_t suffix=disabled_mod(filename)?13:4;
    if(*info->id) SDL_strlcpy(info->name,info->id,sizeof info->name);
    else SDL_utf8strlcpy(info->name,filename,SDL_min(sizeof info->name,strlen(filename)-suffix+1));
    for(char *s=info->name;*s;s++) {
        if(*s=='-' || *s=='_') {
            if(!*info->id && SDL_isdigit(s[1]) && strchr(s+1,'.')) {
                *s=0;
                break;
            }
            *s=' ';
        } else if((s==info->name || s[-1]==' ') && *s>='a' && *s<='z') *s=SDL_toupper(*s);
    }
}
static int SDLCALL load_installed(void *unused) {
    char dir[1200],path[2300];
    mods_path(dir);
    for(int i=0;i<creator.file_count;i++) {
        if(SDL_GetAtomicInt(&installed.cancel)) return 0;
        InstalledMod *mod=&installed.mods[i];
        ModInfo *info=&mod->info;
        SDL_snprintf(path,sizeof path,"%s/%s",dir,mod->filename);
        if(ordinary(path)) read_mod_info(path,info);
        if(!*info->name) fallback_name(info,mod->filename);
    }
    SDL_qsort(installed.mods,creator.file_count,sizeof *installed.mods,compare_mods);
    SDL_SetAtomicInt(&installed.done,1);
    return 0;
}
static bool poll_installed(void) {
    if(!installed.thread || !SDL_GetAtomicInt(&installed.done)) return false;
    SDL_WaitThread(installed.thread,NULL);
    installed.thread=NULL;
    return true;
}
static void show_installed(void) {
    clear_installed();
    creator_page(MANAGE_MODS);
    creator.confirm=creator.file_count=creator.plan.count=0;
    creator.plan.query[0]=0;
    char path[1200],full[2300];
    mods_path(path);
    int count=0;
    char **files=managed_directory(creator.dir,true)?SDL_GlobDirectory(path,"*",0,&count):NULL;
    if(!files) {
        SDL_strlcpy(creator.message,"Cannot read this mods folder. Check access and links.",sizeof creator.message);
        return;
    }
    installed.available=true;
    for(int i=0;i<count;i++) {
        char *name=files[i];
        size_t n=SDL_strlen(name);
        if(n>1024 || strpbrk(name,"/\\") || (!disabled_mod(name) && (n<=4 || SDL_strcasecmp(name+n-4,".jar")))) continue;
        SDL_snprintf(full,sizeof full,"%s/%s",path,name);
        SDL_PathInfo info;
        if(ordinary(full) && SDL_GetPathInfo(full,&info) && info.type==SDL_PATHTYPE_FILE)
            files[creator.file_count++]=name;
    }
    if(creator.file_count) {
        installed.mods=SDL_calloc(creator.file_count,sizeof *installed.mods);
        if(!installed.mods) {
            creator.file_count=0;
            SDL_strlcpy(creator.message,"Insufficient memory to read mods.",sizeof creator.message);
        }
        for(int i=0;i<creator.file_count;i++) {
            InstalledMod *mod=&installed.mods[i];
            SDL_strlcpy(mod->filename,files[i],sizeof mod->filename);
        }
    }
    SDL_free(files);
    if(!creator.file_count) return;
    installed.thread=SDL_CreateThread(load_installed,"Installed mods",NULL);
    if(!installed.thread) load_installed(NULL);
}
void manage_instance(const char *dir,const char *name,const char *game,const char *loader,bool pack) {
    if(catalog_thread || installer || pending_play || game_running()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Manage instance","Finish the current task or close Minecraft first.",SDL_GetRenderWindow(canvas));
        return;
    }
    int index=0;
    while(index<LOADER_COUNT && SDL_strcasecmp(loader,loader_names[index])) index++;
    new_instance();
    SDL_strlcpy(creator.dir,dir,sizeof creator.dir);
    creator.managed_pack=pack;
    SDL_strlcpy(creator.plan.name,name,sizeof creator.plan.name);
    SDL_strlcpy(creator.plan.game,game,sizeof creator.plan.game);
    creator.plan.loader=index;
    show_installed();
}
static void change_file(int index,bool remove) {
    char dir[1200],src[2300],dst[2300];
    if(index<0 || index>=creator.file_count) return;
    mods_path(dir);
    InstalledMod *mod=&installed.mods[index];
    const char *name=mod->filename;
    SDL_snprintf(src,sizeof src,"%s/%s",dir,name);
    SDL_snprintf(dst,sizeof dst,"%s.disabled",src);
    if(disabled_mod(name)) dst[SDL_strlen(src)-9]=0;
    SDL_PathInfo info;
    bool ok=managed_directory(creator.dir,false) && ordinary(src) &&
        SDL_GetPathInfo(src,&info) && info.type==SDL_PATHTYPE_FILE;
    if(ok) ok=remove?SDL_RemovePath(src):(!SDL_GetPathInfo(dst,&info) && SDL_RenamePath(src,dst));
    creator.confirm=0;
    creator.message[0]=0;
    if(!ok) {
        SDL_strlcpy(creator.message,"Could not change file. Check permissions or duplicate names.",sizeof creator.message);
    } else if(remove) {
        SDL_DestroyTexture(mod->texture);
        SDL_DestroySurface(mod->info.icon);
        creator.file_count--;
        SDL_memmove(mod,mod+1,(creator.file_count-index)*sizeof *mod);
    } else {
        SDL_strlcpy(mod->filename,dst+SDL_strlen(dir)+1,sizeof mod->filename);
    }
}
static void manage_action(int id) {
    nhits=0;
    if(id==EDIT_QUERY && !creator.confirm) {
        edit_creator(EDIT_QUERY);
        return;
    }
    edit_creator(0);
    if(creator.confirm) {
        if(id==CANCEL_CHANGE) creator.confirm=0;
        else if(id==CONFIRM_CHANGE) {
            if(creator.confirm<0) {
                creator.confirm=0;
                start_catalog(DELETE_PROFILE);
            } else change_file(creator.confirm-1,true);
        }
        return;
    }
    if(id==CLEAR_MOD_FILTER) {
        creator.mod_filter[0]=0;
        creator.first=0;
        edit_creator(EDIT_QUERY);
    } else if(id==OPEN_GAME) open_game_folder();
    else if(id==RELOAD_FILES) show_installed();
    else if(id==DELETE_GAME) creator.confirm=-1;
    else if(id==FIND_MODS) {
        clear_installed();
        creator_page(BROWSE_MODS);
        creator.valid=false;
        edit_creator(EDIT_QUERY);
        queue_search(0);
    } else if(id==SCROLL_UP) creator.first-=VISIBLE_ROWS;
    else if(id==SCROLL_DOWN) creator.first+=VISIBLE_ROWS;
    else if(id>=TOGGLE_FILE && id<REMOVE_FILE) change_file(creator.visible_files[id-TOGGLE_FILE],false);
    else if(id>=REMOVE_FILE && id<REMOVE_FILE+VISIBLE_ROWS) creator.confirm=creator.visible_files[id-REMOVE_FILE]+1;
}
static void creator_field(int,float,float,float,const char *,const char *);
static void draw_manager(float x,float y) {
    InstancePlan *p=&creator.plan;
    project_label(p->name,x,y+85,18,ink,396);
    char detail[128];
    SDL_snprintf(detail,sizeof detail,"%s   /   %s   /   %d mods",p->loader<LOADER_COUNT?loader_names[p->loader]:"Unknown",p->game,creator.file_count);
    instance_text(detail,x,y+111,15,card_dim,390,TEXT_LEFT);
    if(creator.confirm) {
        bool deleting=creator.confirm<0;
        instance_text(deleting?"Delete this instance?":"Remove this mod?",x,y+192,22,ink,682,TEXT_CENTER);
        project_label(deleting?p->name:installed.mods[creator.confirm-1].info.name,x+30,y+239,16,card_ink,622);
        if(!deleting) project_label(installed.mods[creator.confirm-1].filename,x+30,y+262,13,card_dim,622);
        instance_text(deleting?"This permanently deletes all worlds, mods, settings and other files in this instance.":
            "This permanently removes the file. Other mods may depend on it.",x+30,y+305,15,0xffb7ac,630,TEXT_LEFT);
        creator_button(CANCEL_CHANGE,IC_NONE,"Cancel",x+310,y+374,142,OUTLINE);
        creator_button(CONFIRM_CHANGE,IC_TRASH,deleting?"Delete instance":"Remove mod",x+466,y+374,186,PRIMARY);
        return;
    }
    creator_button(OPEN_GAME,IC_FOLDER,"Open folder",x+395,y+95,142,OUTLINE);
    creator_button(installed.available && p->loader<LOADER_COUNT?FIND_MODS:0,IC_PLUS,"Add mods",x+547,y+95,135,PRIMARY);
    bool filtered=*creator.mod_filter!=0;
    creator_field(EDIT_QUERY,x,y+132,filtered?582:624,"Search installed mods",creator.mod_filter);
    if(filtered) creator_button(CLEAR_MOD_FILTER,IC_X,"",x+588,y+151,36,PLAIN);
    creator_button(RELOAD_FILES,IC_REFRESH,"",x+636,y+151,46,OUTLINE);
    if(installed.thread) {
        instance_text("Reading installed mods…",x,y+300,16,card_dim,682,TEXT_CENTER);
        return;
    }
    int matches=0,shown=0,last[VISIBLE_ROWS];
    for(int i=0;i<creator.file_count;i++) {
        ModInfo *info=&installed.mods[i].info;
        if(filtered && !SDL_strcasestr(info->name,creator.mod_filter) &&
            !SDL_strcasestr(info->id,creator.mod_filter) &&
            !SDL_strcasestr(installed.mods[i].filename,creator.mod_filter)) continue;
        // Keep a rolling last page so scrolling beyond the end stays full.
        last[matches%VISIBLE_ROWS]=i;
        if(matches>=creator.first && shown<VISIBLE_ROWS) creator.visible_files[shown++]=i;
        matches++;
    }
    int first=SDL_clamp(creator.first,0,SDL_max(0,matches-VISIBLE_ROWS));
    if(first!=creator.first) {
        creator.first=first;
        shown=matches-first;
        for(int k=0;k<shown;k++) creator.visible_files[k]=last[(first+k)%VISIBLE_ROWS];
    }
    for(int k=0;k<shown;k++) {
        int i=creator.visible_files[k];
        InstalledMod *mod=&installed.mods[i];
        ModInfo *info=&mod->info;
        bool off=disabled_mod(installed.mods[i].filename);
        float cy=y+203+k*49;
        instance_panel((SDL_FRect){x,cy-22,682,44},off?0x302d39:0x393644,
                       off?0x191821:card_fill,false);
        if(info->icon) {
            mod->texture=SDL_CreateTextureFromSurface(canvas,info->icon);
            SDL_DestroySurface(info->icon);
            info->icon=NULL;
        }
        SDL_FRect tile=aligned((SDL_FRect){x+10,cy-15,30,30});
        if(mod->texture) {
            SDL_SetTextureAlphaMod(mod->texture,off?125:255);
            SDL_RenderTexture(canvas,mod->texture,NULL,&tile);
        } else {
            box(tile.x,tile.y,tile.w,tile.h,0x303342);
            mark(IC_CUBE,x+16,cy,18,off?muted:card_ink);
        }
        project_label(info->name,x+52,cy,16,off?card_dim:ink,285);
        project_label(info->version,x+346,cy,14,card_dim,93);
        box(snap(x+451),snap(cy-3),snap(6),snap(6),off?muted:0x84d8ad);
        creator_button(TOGGLE_FILE+k,IC_NONE,off?"Enable":"Disable",x+468,cy,94,OUTLINE);
        creator_button(REMOVE_FILE+k,IC_TRASH,"Remove",x+570,cy,104,PLAIN);
    }
    if(!matches && !*creator.message)
        instance_text(filtered?"No matching mods":"No mods installed",x,y+294,16,card_dim,682,TEXT_CENTER);
    if(matches) {
        creator_button(first?SCROLL_UP:0,IC_BACK,"",x,y+443,32,PLAIN);
        SDL_snprintf(detail,sizeof detail,"%d – %d of %d",first+1,first+shown,matches);
        instance_text(detail,x+34,y+443,13,card_dim,132,TEXT_CENTER);
        creator_button(first+shown<matches?SCROLL_DOWN:0,IC_RIGHT,"",x+168,y+443,32,PLAIN);
    }
    instance_text(creator.message,x,y+483,14,0xffb7ac,486,TEXT_LEFT);
    creator_button(DELETE_GAME,IC_TRASH,"Delete instance",x+500,y+483,182,OUTLINE);
}
