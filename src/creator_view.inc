static void choice_card(int id,float x,float y,const char *title,const char *line1,const char *line2) {
    bool pack=id==FROM_PACK;
    SDL_FRect b=aligned((SDL_FRect){x,y,333,250});
    bool hot=hitbox(id,b.x,b.y,b.w,b.h);
    float edge=(hot?2.f:1.f)/pixel_scale;
    instance_panel(b,hot?accent:card_edge,hot?0x2b2838:card_fill,hot);
    scenery(pack,(SDL_FRect){b.x+edge,b.y+edge,b.w-2*edge,snap(129)});
    box(x+17,y+106,46,46,card_fill);
    box(x+20,y+109,40,40,pack?0x403164:0x532c39);
    mark(pack?IC_LAYERS:IC_WAND,x+29,y+129,22,pack?0xcbb8ff:0xffabb2);
    instance_text(title,x+20,y+174,20,ink,267,TEXT_LEFT);
    mark(IC_RIGHT,x+291,y+174,19,hot?accent:card_dim);
    instance_text(line1,x+20,y+207,16,card_dim,297,TEXT_LEFT);
    instance_text(line2,x+20,y+227,16,card_dim,297,TEXT_LEFT);
}
static void creator_field(int id,float x,float y,float width,const char *hint,const char *s) {
    SDL_FRect b=aligned((SDL_FRect){x,y,width,38});
    bool hot=hitbox(id,b.x,b.y,b.w,b.h);
    bool active=creator.editing==id;
    instance_panel(b,active?accent:hot?muted:card_edge,0x111019,false);
    if(id==EDIT_QUERY) {
        mark(IC_SEARCH,snap(x+11),snap(y+19),17,card_dim);
        x+=24;
        width-=24;
    }
    if(active && creator.select_all && *s)
        box(snap(x+10),snap(y+7),snap(SDL_min(width-22,instance_width(s,16)+3)),snap(24),0x435268);
    float typed=instance_text(*s?s:hint,x+12,y+19,16,*s?ink:card_dim,width-26,TEXT_TAIL);
    if(active && !creator.select_all && SDL_GetTicks()%1000<520)
        box(snap(x+12+(*s?typed:0)),snap(y+10),1/pixel_scale,snap(18),ink);
}
static void project_row(Project *row,int i,float x,float y) {
    bool hot=hitbox(RESULT_ROW+i,x,y,682,66);
    int selected=chosen_mod(row);
    bool added=creator.page==BROWSE_MODS && selected>=0;
    instance_panel((SDL_FRect){x,y,682,66},added?accent:hot?0x898395:card_edge,
                   hot?0x2d293a:card_fill,added);
    SDL_Texture *icon=creator.review?NULL:creator.icons[i];
    if(creator.review) {
        for(int k=0;k<creator.count;k++) if(!strcmp(creator.list[k].id,row->id)) {
            icon=creator.icons[k];
            break;
        }
    }
    if(icon) SDL_RenderTexture(canvas,icon,NULL,&(SDL_FRect){snap(x+12),snap(y+10),snap(46),snap(46)});
    else {
        box(snap(x+12),snap(y+10),snap(46),snap(46),0x303944);
        mark(creator.plan.pack?IC_LAYERS:IC_CUBE,x+23,y+33,24,card_dim);
    }
    float title=SDL_min(251.f,instance_width(row->name,16));
    project_label(row->name,x+71,y+20,16,card_ink,title);
    char author[110],downloads[64];
    SDL_snprintf(author,sizeof author,"by %s",*row->author?row->author:"Unknown");
    project_label(author,x+81+title,y+20,13,card_dim,374-title);
    double n=row->downloads;
    if(n>=1000000) SDL_snprintf(downloads,sizeof downloads,"%.1fM",n/1000000);
    else if(n>=1000) SDL_snprintf(downloads,sizeof downloads,"%.1fK",n/1000);
    else SDL_snprintf(downloads,sizeof downloads,"%.0f",n);
    mark(IC_DOWNLOAD,x+465,y+20,14,card_dim);
    instance_text(downloads,x+485,y+20,13,card_dim,62,TEXT_LEFT);
    creator_right("Modrinth",x+665,y+20,13,card_dim);
    project_label(row->summary,x+71,y+45,13,body,480);
    creator_right(creator.plan.pack?"View releases":added?"Remove":"+ Add",x+665,y+45,14,card_ink);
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
        instance_text(*p->query?"Searching...":p->pack?"Loading popular modpacks...":"Loading popular mods...",x,y+95,16,card_dim,682,TEXT_CENTER);
        return;
    }
    if(!count) {
        const char *empty=creator.review?"No mods selected":creator.last_job==-1?
            (p->pack?"Search for a modpack to get started":"Search for mods or create an empty instance"):
            "No compatible results found";
        instance_text(empty,x,y+90,16,card_dim,682,TEXT_CENTER);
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
        instance_panel((SDL_FRect){x,top_y,682,38},chosen?accent:hot?0x898395:card_edge,
                       hot||chosen?0x2d293a:card_fill,chosen);
        float cy=top_y+19;
        mark(game?IC_CUBE:chosen?IC_CHECK:IC_DOWNLOAD,x+12,cy,17,chosen?ink:card_dim);
        project_label(game?row->game:row->name,x+41,cy,16,card_ink,445);
        char info[100];
        if(release) SDL_snprintf(info,sizeof info,"%s    %s",row->game,loader_names[row->loader]);
        else SDL_strlcpy(info,game?"Choose version":"View releases",sizeof info);
        creator_right(info,x+664,cy,14,card_dim);
    }
    if(count>visible) {
        char range[64];
        SDL_snprintf(range,sizeof range,"%d - %d of %d",creator.first+1,creator.first+visible,count);
        creator_button(creator.first?SCROLL_UP:0,IC_BACK,"",x,y+235,32,PLAIN);
        instance_text(range,x+33,y+235,13,card_dim,104,TEXT_CENTER);
        creator_button(creator.first+visible<count?SCROLL_DOWN:0,IC_RIGHT,"",x+140,y+235,32,PLAIN);
    }
    if(!creator.review && (p->offset || creator.more)) {
        if(!browsing()) creator_button(p->offset?PREV_BATCH:0,IC_NONE,"Previous",x+230,y+235,92,PLAIN);
        if(creator.more) creator_button(searching()?0:NEXT_BATCH,IC_NONE,searching()?"Loading...":"More results",x+326,y+235,112,PLAIN);
    }
}
static void creator_progress(float x,float y) {
    const char *messages[]={"Loading Minecraft releases","Searching the catalog","Loading pack releases",
        "Checking files and required dependencies","Installing and verifying files","Installing mods and dependencies","Deleting instance"};
    int current=SDL_GetAtomicInt(&catalog_job.current),total=SDL_GetAtomicInt(&catalog_job.total);
    int percent=SDL_GetAtomicInt(&catalog_job.percent);
    bool canceled=SDL_GetAtomicInt(&catalog_job.cancel);
    instance_text(canceled?"Canceling...":messages[catalog_job.action],x,y+63,18,card_ink,682,TEXT_CENTER);
    box(x+141,y+100,400,5,card_edge);
    if(total || percent) {
        float amount=total?((float)SDL_max(current-1,0)+percent/100.f)/total:percent/100.f;
        box(x+141,y+100,SDL_clamp(amount,0.f,1.f)*400,5,accent);
    } else box(x+141+310*(.5f+.5f*SDL_sinf(SDL_GetTicks()*.004f)),y+100,90,5,accent);
    char progress_text[64]="";
    if(total) SDL_snprintf(progress_text,sizeof progress_text,"%d / %d",current,total);
    else if(percent) SDL_snprintf(progress_text,sizeof progress_text,"%d%%",percent);
    instance_text(progress_text,x,y+131,15,card_dim,682,TEXT_CENTER);
}
static void draw_creator(int width,int height,float density) {
    InstancePlan *p=&creator.plan;
    bool initial=creator.page==CHOOSE_SOURCE;
    float h=initial?378:524;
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
    accent=tint(0xff5665,prefs.accent);
    SDL_FRect window_rect=aligned((SDL_FRect){x,y,730,h});
    box(window_rect.x,window_rect.y+snap(5),window_rect.w,window_rect.h,0x090c11);
    instance_panel(window_rect,0x575361,0x15141d,false);
    x+=24;
    const char *title[]={"New instance","Start from scratch","Add mods","Find a modpack","Choose a release","Manage instance"};
    bool deleting=catalog_thread && catalog_job.action==DELETE_PROFILE;
    if(!initial && creator.page!=MANAGE_MODS && !deleting) creator_button(GO_BACK,IC_BACK,"",x,y+38,32,PLAIN);
    instance_text(title[creator.page],x+(initial || creator.page==MANAGE_MODS?0:44),y+38,24,card_ink,335,TEXT_LEFT);
    if(!deleting) creator_button(DISMISS,IC_X,"",x+650,y+38,32,PLAIN);
    if(!initial) box(snap(x),snap(y+61),snap(682),1/scale,0x393544);
    if(initial) {
        instance_text("Each instance has its own game folder, mods and saves.",x,y+69,15,card_dim,660,TEXT_LEFT);
        choice_card(FROM_SCRATCH,x,y+103,"Start from scratch",
            "Choose a version and loader, then","add your own mods.");
        choice_card(FROM_PACK,x+349,y+103,"Modpack",
            "Install a ready-made pack from","Modrinth.");
    } else if(catalog_thread && !searching()) {
        creator_progress(x,y+152);
    } else if(creator.page==MANAGE_MODS) {
        draw_manager(x,y);
    } else {
        if(creator.page==SETUP_INSTANCE) {
            creator_field(EDIT_NAME,x,y+76,402,"Instance name",p->name);
            creator_field(EDIT_QUERY,x+414,y+76,268,"Filter Minecraft versions",creator.game_filter);
            for(int i=0;i<LOADER_COUNT;i++)
                creator_button(LOADERS+i,IC_NONE,loader_names[i],x+173*i,y+147,163,i==p->loader?PRIMARY:OUTLINE);
        } else if(creator.page==PACK_RELEASES) {
            project_label(p->name,x,y+95,20,ink,682);
            instance_text("Select a release",x,y+146,15,card_dim,330,TEXT_LEFT);
            creator_right("Minecraft    /    Loader",x+664,y+146,14,card_dim);
            creator_button(*p->release.file?CREATE_NOW:0,IC_DOWNLOAD,"Install pack",x+514,y+479,168,PRIMARY);
        } else {
            if(!p->pack) {
                char selection[120];
                SDL_snprintf(selection,sizeof selection,"%s  /  %s",loader_names[p->loader],p->game);
                creator_right(selection,x+615,y+38,15,card_dim);
            }
            creator_field(EDIT_QUERY,x,y+76,552,p->pack?"Search for modpacks":"Search for compatible mods",p->query);
            creator_button(DO_SEARCH,IC_SEARCH,"Search",x+564,y+95,118,PRIMARY);
            creator_button(SOURCE_MR,IC_NONE,"Modrinth",x,y+147,125,!creator.review?PRIMARY:OUTLINE);
            if(!p->pack) {
                char selected[64];
                SDL_snprintf(selected,sizeof selected,"Selected (%d)",p->count);
                creator_button(REVIEW_MODS,IC_CHECK,selected,x+524,y+147,158,creator.review?PRIMARY:OUTLINE);
                if(creator.dependencies && creator.valid && creator.review) {
                    char deps[64];
                    SDL_snprintf(deps,sizeof deps,"%d required dependencies",creator.dependencies);
                    creator_right(deps,x+680,y+416,13,card_dim);
                }
                creator_button(creator.valid && (!*creator.dir || p->count)?CREATE_NOW:0,IC_PLUS,*creator.dir?"Install mods":"Create instance",x+510,y+479,172,PRIMARY);
            }
        }
        creator_results(x,y+181);
        if(*creator.message) {
            instance_text(creator.message,x,y+477,14,0xffb7ac,500,TEXT_LEFT);
            if(creator.last_job==LIST_GAMES || creator.last_job==LIST_RELEASES)
                creator_button(RETRY_JOB,IC_REFRESH,"Retry",x+554,y+478,122,OUTLINE);
        } else if(creator.page==BROWSE_MODS) instance_text(p->name,x,y+478,15,card_dim,490,TEXT_LEFT);
    }
    SDL_SetRenderScale(canvas,1,1);
}
