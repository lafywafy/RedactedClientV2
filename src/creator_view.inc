static const Uint32 card_fill=0x1c222a,card_edge=0x343b45,card_ink=0xe0e4fa,card_dim=0xa3aab6;

static void choice_card(int id,SettingsIcon icon,float x,float y,const char *title,const char *description) {
    bool hot=hitbox(id,x,y,682,94);
    box(x,y,682,94,14,hot?accent:card_edge);
    box(x+1,y+1,680,92,13,hot?0x252c36:card_fill);
    mark(icon,x+22,y+47,28,hot?ink:0x89949e);
    label(title,x+68,y+33,20,card_ink,590,false);
    label(description,x+68,y+63,15,card_dim,595,false);
}
static void creator_field(int id,float x,float y,float width,const char *hint,const char *s) {
    bool hot=hitbox(id,x,y,width,38);
    bool active=creator.editing==id;
    box(x,y,width,38,8,active?accent:hot?muted:card_edge);
    box(x+1,y+1,width-2,36,7,0x101419);
    if(id==EDIT_QUERY) {
        mark(IC_SEARCH,x+11,y+19,16,muted);
        x+=24; width-=24;
    }
    if(active && creator.select_all) box(x+10,y+7,SDL_min(width-22,text_width(s,15)+3),24,2,0x435268);
    tail_label(*s?s:hint,x+12,y+19,15,*s?ink:muted,width-26);
    if(active && !creator.select_all && SDL_GetTicks()%1000<520)
        box(x+12+SDL_min(width-26,text_width(s,15)),y+10,1,18,0,ink);
}
static void project_label(const char *s,float x,float y,int size,Uint32 color,float width) {
    char shortened[320];
    if(text_width(s,size)>width) {
        TTF_Font *font=fonts[size==13?0:1];
        size_t length=0;
        int measured=0;
        TTF_SetFontSize(font,2*size);
        if(TTF_MeasureString(font,s,0,(int)(2*width-2*size),&measured,&length)) {
            SDL_snprintf(shortened,sizeof shortened,"%.*s…",(int)length,s);
            s=shortened;
        }
    }
    label(s,x,y,size,color,width,false);
}
static void project_row(Project *row,int i,float x,float y) {
    bool hot=hitbox(RESULT_ROW+i,x,y,682,66);
    int selected=chosen_mod(row);
    bool added=creator.page==BROWSE_MODS && selected>=0;
    box(x,y,682,66,9,added?accent:hot?0x526071:card_edge);
    box(x+1,y+1,680,64,8,hot?0x29303b:card_fill);
    SDL_Texture *icon=creator.review?NULL:creator.icons[i];
    if(creator.review) {
        for(int k=0;k<creator.count;k++) if(creator.list[k].curse==row->curse && !strcmp(creator.list[k].id,row->id)) {
            icon=creator.icons[k];
            break;
        }
    }
    if(icon) SDL_RenderTexture(canvas,icon,NULL,&(SDL_FRect){x+12,y+10,46,46});
    else {
        box(x+12,y+10,46,46,8,0x303944);
        mark(creator.plan.pack?IC_LAYERS:IC_CUBE,x+23,y+33,24,card_dim);
    }
    float title=SDL_min(251.f,text_width(row->name,16));
    project_label(row->name,x+71,y+20,16,card_ink,title);
    char author[110],downloads[64];
    SDL_snprintf(author,sizeof author,"by %s",*row->author?row->author:"Unknown");
    project_label(author,x+81+title,y+20,13,card_dim,374-title);
    double n=row->downloads;
    if(n>=1000000) SDL_snprintf(downloads,sizeof downloads,"%.1fM",n/1000000);
    else if(n>=1000) SDL_snprintf(downloads,sizeof downloads,"%.1fK",n/1000);
    else SDL_snprintf(downloads,sizeof downloads,"%.0f",n);
    mark(IC_DOWNLOAD,x+465,y+20,14,card_dim);
    label(downloads,x+485,y+20,13,card_dim,62,false);
    right_label(row->curse?"CurseForge":"Modrinth",x+665,y+20,13,card_dim);
    project_label(row->summary,x+71,y+45,13,body,480);
    right_label(creator.plan.pack?"View releases":added?"Remove":"+ Add",x+665,y+45,14,card_ink);
}
static void creator_results(float x,float y) {
    InstancePlan *p=&creator.plan;
    int rows[MAX_RESULTS],count=0;
    for(int i=0;i<(creator.review?p->count:creator.count);i++) {
        if(creator.page==SETUP_INSTANCE && *creator.game_filter &&
           !SDL_strcasestr(creator.list[i].game,creator.game_filter)) continue;
        rows[count++]=i;
    }
    int visible=browsing()?3:VISIBLE_ROWS;
    creator.first=SDL_clamp(creator.first,0,SDL_max(0,count-visible));
    if(browsing() && (searching() || creator.search_at) && !count) {
        label(*p->query?"Searching...":p->pack?"Loading popular modpacks...":"Loading popular mods...",x,y+95,16,card_dim,682,true);
        return;
    }
    if(!count) {
        const char *empty=creator.review?"No mods selected":creator.last_job==-1?
            (p->pack?"Search for a modpack to get started":"Search for mods or create an empty instance"):
            "No compatible results found";
        label(empty,x,y+90,16,card_dim,682,true);
    }
    for(int k=0;k<visible && creator.first+k<count;k++) {
        int i=rows[creator.first+k];
        Project *row=creator.review?&p->mods[i]:&creator.list[i];
        if(browsing()) {
            project_row(row,i,x,y+71*k);
            continue;
        }
        float top_y=y+42*k;
        bool hot=hitbox(RESULT_ROW+i,x,top_y,682,38);
        bool game=creator.page==SETUP_INSTANCE,release=creator.page==PACK_RELEASES;
        bool chosen=release && !strcmp(row->file,p->release.file) &&
                    row->loader==p->loader && !strcmp(row->game,p->game);
        box(x,top_y,682,38,7,chosen?accent:hot?0x46515d:card_edge);
        box(x+1,top_y+1,680,36,6,hot||chosen?0x29303b:card_fill);
        float cy=top_y+19;
        mark(game?IC_CUBE:chosen?IC_CHECK:IC_DOWNLOAD,x+12,cy,17,chosen?ink:card_dim);
        label(game?row->game:row->name,x+41,cy,15,card_ink,445,false);
        char info[100];
        if(release) SDL_snprintf(info,sizeof info,"%s    %s",row->game,loader_names[row->loader]);
        else SDL_strlcpy(info,game?"Choose version":"View releases",sizeof info);
        right_label(info,x+664,cy,14,card_dim);
    }
    if(count>visible) {
        char range[64];
        SDL_snprintf(range,sizeof range,"%d - %d of %d",creator.first+1,creator.first+visible,count);
        action(creator.first?SCROLL_UP:0,IC_BACK,"",x,y+235,32,PLAIN);
        label(range,x+33,y+235,13,card_dim,104,true);
        action(creator.first+visible<count?SCROLL_DOWN:0,IC_RIGHT,"",x+140,y+235,32,PLAIN);
    }
    if(!creator.review && (p->offset || creator.more)) {
        if(!browsing()) action(p->offset?PREV_BATCH:0,IC_NONE,"Previous",x+230,y+235,92,PLAIN);
        if(creator.more) action(searching()?0:NEXT_BATCH,IC_NONE,searching()?"Loading...":"More results",x+326,y+235,112,PLAIN);
    }
}
static void creator_progress(float x,float y) {
    const char *messages[]={"Loading Minecraft releases","Searching the catalog","Loading pack releases",
        "Checking files and required dependencies","Installing and verifying files"};
    int current=SDL_GetAtomicInt(&catalog_job.current),total=SDL_GetAtomicInt(&catalog_job.total);
    int percent=SDL_GetAtomicInt(&catalog_job.percent);
    bool canceled=SDL_GetAtomicInt(&catalog_job.cancel);
    label(canceled?"Canceling...":messages[catalog_job.action],x,y+63,18,card_ink,682,true);
    box(x+141,y+100,400,5,3,card_edge);
    if(total || percent) {
        float amount=total?((float)SDL_max(current-1,0)+percent/100.f)/total:percent/100.f;
        box(x+141,y+100,SDL_clamp(amount,0.f,1.f)*400,5,3,accent);
    } else box(x+141+310*(.5f+.5f*SDL_sinf(SDL_GetTicks()*.004f)),y+100,90,5,3,accent);
    char progress_text[64]="";
    if(total) SDL_snprintf(progress_text,sizeof progress_text,"%d / %d",current,total);
    else if(percent) SDL_snprintf(progress_text,sizeof progress_text,"%d%%",percent);
    label(progress_text,x,y+131,14,card_dim,682,true);
}
static void draw_creator(int width,int height,float density) {
    InstancePlan *p=&creator.plan;
    bool initial=creator.page==CHOOSE_SOURCE;
    float h=initial?304:524;
    float scale=SDL_min(SDL_min((width-28)/730.f,(height-24)/h),SDL_max(1.f,height/720.f));
    float x=(width/scale-730)/2,y=(height/scale-h)/2;
    SDL_SetRenderDrawColor(canvas,4,6,12,190);
    SDL_RenderFillRect(canvas,NULL);
    SDL_SetRenderScale(canvas,scale,scale);
    pixel_scale=scale;
    unit=scale/density;
    SDL_GetMouseState(&mousex,&mousey);
    mousex/=unit; mousey/=unit;
    clipping=compact=false;
    nhits=0;
    accent=tint(0xff4550,prefs.accent);
    box(x,y+5,730,h,19,0x090c11);
    box(x,y,730,h,19,0x343c47);
    box(x+1,y+1,728,h-2,18,0x141920);
    x+=24;
    const char *title[]={"New instance","Start from scratch","Add mods","Find a modpack","Choose a release"};
    if(!initial) action(GO_BACK,IC_BACK,"",x,y+38,32,PLAIN);
    label(title[creator.page],x+(initial?0:44),y+38,23,card_ink,335,false);
    action(DISMISS,IC_X,"",x+650,y+38,32,PLAIN);
    if(initial) {
        choice_card(FROM_SCRATCH,IC_WAND,x,y+76,"Start from scratch",
            "Pick a loader and version, then add mods to a separate game folder.");
        choice_card(FROM_PACK,IC_LAYERS,x,y+182,"Modpack",
            "Install a Modrinth or CurseForge pack in its own game folder.");
    } else if(catalog_thread && !searching()) {
        creator_progress(x,y+152);
    } else {
        if(creator.page==SETUP_INSTANCE) {
            creator_field(EDIT_NAME,x,y+76,402,"Instance name",p->name);
            creator_field(EDIT_QUERY,x+414,y+76,268,"Filter Minecraft versions",creator.game_filter);
            for(int i=0;i<LOADER_COUNT;i++)
                action(LOADERS+i,IC_NONE,loader_names[i],x+173*i,y+147,163,i==p->loader?PRIMARY:OUTLINE);
        } else if(creator.page==PACK_RELEASES) {
            label(p->name,x,y+95,20,ink,682,false);
            label("Select a release",x,y+146,15,card_dim,330,false);
            right_label("Minecraft    /    Loader",x+664,y+146,14,card_dim);
            action(*p->release.file?CREATE_NOW:0,IC_DOWNLOAD,"Install pack",x+514,y+479,168,PRIMARY);
        } else {
            if(!p->pack) {
                char selection[120];
                SDL_snprintf(selection,sizeof selection,"%s  /  %s",loader_names[p->loader],p->game);
                right_label(selection,x+615,y+38,15,card_dim);
            }
            creator_field(EDIT_QUERY,x,y+76,552,p->pack?"Search for modpacks":"Search for compatible mods",p->query);
            action(DO_SEARCH,IC_SEARCH,"Search",x+564,y+95,118,PRIMARY);
            action(SOURCE_MR,IC_NONE,"Modrinth",x,y+147,125,!creator.review&&!p->curse?PRIMARY:OUTLINE);
            action(SOURCE_CF,IC_NONE,"CurseForge",x+134,y+147,135,!creator.review&&p->curse?PRIMARY:OUTLINE);
            if(!p->pack) {
                char selected[64];
                SDL_snprintf(selected,sizeof selected,"Selected (%d)",p->count);
                action(REVIEW_MODS,IC_CHECK,selected,x+524,y+147,158,creator.review?PRIMARY:OUTLINE);
                if(creator.dependencies && creator.valid && creator.review) {
                    char deps[64];
                    SDL_snprintf(deps,sizeof deps,"%d required dependencies",creator.dependencies);
                    right_label(deps,x+680,y+416,13,card_dim);
                }
                action(creator.valid?CREATE_NOW:0,IC_PLUS,"Create instance",x+510,y+479,172,PRIMARY);
            }
        }
        creator_results(x,y+181);
        if(*creator.message) {
            label(creator.message,x,y+477,14,0xffb7ac,500,false);
            if(creator.last_job==LIST_GAMES || creator.last_job==LIST_RELEASES)
                action(RETRY_JOB,IC_REFRESH,"Retry",x+554,y+478,122,OUTLINE);
        } else if(creator.page==BROWSE_MODS) label(p->name,x,y+478,15,card_dim,490,false);
    }
    SDL_SetRenderScale(canvas,1,1);
}
