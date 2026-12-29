// Settings use one logical coordinate space for painting, clipping and pointer input.
static const Uint32 paper=0x141416,rail=0x101012,rule=0x29292c,panel=0x202023;
static const Uint32 ink=0xf2f2f3,body=0xc9c9ce,sub=0x9b9ba3,muted=0x83838c;
static const Uint32 border=0x37373c,raised=0x303034;
static float rail_w,base_y,row_h;
static bool compact,short_window;

// Use a single alpha mask per box size. Independently scaled slices can
// leave one-pixel seams in the software renderer at fractional DPI.
typedef struct { int w,h,r; SDL_Texture *texture; } Mask;
static Mask masks[48];
static unsigned mask_index;
static void clear_masks(void) {
    for(int i=0;i<SDL_arraysize(masks);i++) {
        SDL_DestroyTexture(masks[i].texture);
        SDL_zero(masks[i]);
    }
}
static SDL_Texture *rounded_mask(int w,int h,int radius) {
    for(int i=0;i<SDL_arraysize(masks);i++) {
        Mask *m=&masks[i];
        if(m->w==w && m->h==h && m->r==radius) return m->texture;
    }
    SDL_Surface *s=SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32);
    if(!s) return NULL;
    SDL_FillSurfaceRect(s,NULL,0xffffffff);
    for(int j=0;j<radius;j++) for(int i=0;i<radius;i++) {
        float a=radius-i-.5f,b=radius-j-.5f;
        Uint8 alpha=(Uint8)(SDL_clamp(radius+.5f-SDL_sqrtf(a*a+b*b),0.f,1.f)*255);
        SDL_WriteSurfacePixel(s,i,j,255,255,255,alpha);
        SDL_WriteSurfacePixel(s,w-1-i,j,255,255,255,alpha);
        SDL_WriteSurfacePixel(s,i,h-1-j,255,255,255,alpha);
        SDL_WriteSurfacePixel(s,w-1-i,h-1-j,255,255,255,alpha);
    }
    Mask *m=&masks[mask_index++%SDL_arraysize(masks)];
    SDL_DestroyTexture(m->texture);
    *m=(Mask){w,h,radius,SDL_CreateTextureFromSurface(canvas,s)};
    SDL_DestroySurface(s);
    return m->texture;
}
static float pixel_scale;
static void box(float x,float y,float w,float h,float radius,Uint32 c) {
    if(w<=0 || h<=0 || (clipping && (y+h<=top || y>=bottom))) return;
    SDL_FRect b={x,y,w,h};
    if(radius>0) {
        int pw=(int)SDL_roundf(w*pixel_scale),ph=(int)SDL_roundf(h*pixel_scale);
        int d=SDL_min((int)SDL_roundf(radius*pixel_scale),SDL_min(pw,ph)/2);
        SDL_Texture *mask=d?rounded_mask(pw,ph,d):NULL;
        if(mask) {
            SDL_SetTextureColorMod(mask,c>>16,c>>8,c);
            SDL_RenderTexture(canvas,mask,NULL,&b);
            return;
        }
    }
    SDL_SetRenderDrawColor(canvas,c>>16,c>>8,c,255);
    SDL_RenderFillRect(canvas,&b);
}
static void divider(float y) { box(left,y,span,1,0,rule); }
static bool hitbox(int id,float x,float y,float w,float h) {
    if(clipping) {
        h=SDL_min(y+h,bottom)-SDL_max(y,top);
        y=SDL_max(top,y);
    }
    if(!id || h<=0 || nhits>=320) return false;
    targets[nhits].action=id;
    targets[nhits++].rect=(SDL_FRect){x,y,w,h};
    return mousex>=x && mousex<x+w && mousey>=y && mousey<y+h;
}
static SDL_Texture *label_tex(const char *s,int size) {
    if(!s || !*s) return NULL;
    for(int i=0;i<180;i++) if(cache[i].key && cache[i].size==size && !SDL_strcmp(cache[i].key,s)) return cache[i].texture;
    int weight=size>=20?2:size==13?0:1;
    if(!fonts[weight]) {
        char file[1200];
        SDL_snprintf(file,sizeof file,"%sassets/Inter-%s.ttf",SDL_GetBasePath(),weight==2?"SemiBold":weight==1?"Medium":"Regular");
        fonts[weight]=TTF_OpenFont(file,2*size);
    }
    TTF_Font *f=fonts[weight];
    if(!f) return NULL;
    TTF_SetFontSize(f,2*size);
    SDL_Surface *surface=TTF_RenderText_Blended(f,s,0,(SDL_Color){255,255,255,255});
    if(!surface) return NULL;
    Glyph *g=&cache[cache_index++%180];
    SDL_DestroyTexture(g->texture); SDL_free(g->key);
    *g=(Glyph){SDL_strdup(s),size,SDL_CreateTextureFromSurface(canvas,surface)};
    SDL_DestroySurface(surface);
    return g->texture;
}
static void label(const char *s,float x,float cy,int size,Uint32 c,float maxw,bool center) {
    if(maxw<=0 || (clipping && (cy<top-size || cy>bottom+size))) return;
    SDL_Texture *t=label_tex(s,size);
    if(!t) return;
    SDL_SetTextureColorMod(t,c>>16,c>>8,c);
    float width=SDL_min(maxw,t->w/2);
    SDL_FRect src={0,0,width*2,t->h},dst={x+(center?(maxw-width)/2:0),cy-t->h/4,width,t->h/2};
    dst.x=SDL_roundf(dst.x);
    dst.y=SDL_roundf(dst.y);
    SDL_RenderTexture(canvas,t,&src,&dst);
}

static float text_width(const char *s,int size) {
    SDL_Texture *t=label_tex(s,size);
    return t?t->w/2:0;
}
static void right_label(const char *s,float right,float cy,int size,Uint32 c) {
    float w=text_width(s,size);
    label(s,right-w,cy,size,c,w,false);
}
// Keep the distinguishing end of paths and long editable values in view.
static void tail_label(const char *s,float x,float cy,int size,Uint32 c,float maxw) {
    SDL_Texture *t=label_tex(s,size);
    if(!t || maxw<=0) return;
    float width=SDL_min(maxw,t->w/2);
    SDL_SetTextureColorMod(t,c>>16,c>>8,c);
    SDL_FRect src={t->w-width*2,0,width*2,t->h};
    SDL_FRect out={x,SDL_roundf(cy-t->h/4),width,t->h/2};
    SDL_RenderTexture(canvas,t,&src,&out);
}

enum ButtonStyle { PLAIN, OUTLINE, PRIMARY };
static void action(int id,SettingsIcon icon,const char *s,float x,float cy,float w,enum ButtonStyle style) {
    float h=compact?30:34;
    bool hot=hitbox(id,x,cy-h/2,w,h);
    bool pressed_here=hot && id==down;
    Uint32 fg=id?ink:muted;
    if(style==PRIMARY && id) {
        box(x,cy-h/2,w,h,7,pressed_here?0xc6c6ca:hot?0xffffff:0xe9e9eb);
        fg=0x151517;
    } else if(style==OUTLINE) {
        box(x,cy-h/2,w,h,7,hot?0x525258:border);
        box(x+1,cy-h/2+1,w-2,h-2,6,pressed_here?rail:hot?0x2a2a2f:panel);
    } else if(hot) box(x,cy-h/2,w,h,6,pressed_here?raised:panel);
    else if(id) fg=body;
    int size=compact?13:14;
    float label_w=text_width(s,size);
    float gap=icon==IC_NONE?0:label_w?23:16;
    float start=x+(w-label_w-gap)/2;
    if(gap) mark(icon,start,cy,16,fg);
    label(s,start+gap,cy,size,fg,w-gap,false);
}

static void field(int id,const char *hint,float x,float cy,float w) {
    bool lookup=id==SEARCH;
    const char *s=lookup?search:draft.field[id-INPUT];
    float h=compact?30:35;
    bool hot=hitbox(id,x,cy-h/2,w,h);
    box(x,cy-h/2,w,h,7,id==focus?accent:hot?0x505054:lookup?0x2a2a2e:border);
    box(x+1,cy-h/2+1,w-2,h-2,6,id==focus && all_selected?0x39393f:lookup?0x19191c:rail);
    float start=x+11,end=x+w-11;
    if(lookup) {
        mark(IC_SEARCH,x+10,cy,16,sub);
        start+=21;
        if(*s) {
            bool over=hitbox(CLEAR_SEARCH,x+w-32,cy-15,32,30);
            mark(IC_X,x+w-25,cy,16,over?ink:sub);
            end-=21;
        } else if(!focus && w>168) right_label("Ctrl K",end,cy,12,muted);
    }
    int size=lookup?13:14;
    tail_label(*s?s:hint,start,cy,size,*s?ink:muted,end-start);
    if(id==focus && !all_selected && SDL_GetTicks()%1000<600)
        box(start+SDL_min(end-start,text_width(s,size))+1,cy-8,1,16,0,ink);
}
static void segments(const int *ids,const char *const *items,int n,int selected,float cy,float w) {
    float x=left+span-w,h=compact?32:36;
    box(x,cy-h/2,w,h,8,0x0d0d0f);
    float cell=(w-6)/n;
    for(int i=0;i<n;i++) {
        float a=x+3+cell*i;
        bool hot=hitbox(ids[i],a,cy-h/2,cell,h);
        if(i==selected || hot) box(a,cy-h/2+3,cell,h-6,5,i==selected?0x343438:panel);
        label(items[i],a,cy,13,i==selected?ink:hot?body:sub,cell,true);
    }
}
static float group(const char *title,float y) {
    label(title,left,y+19,15,ink,span,false);
    return y+42;
}
static void row(float y,SettingsIcon icon,const char *name,const char *details,float control) {
    float x=left,cy=y+row_h/2;
    if(icon!=IC_NONE) {
        mark(icon,x,cy,21,0xb6b6bf);
        x+=compact?32:39;
    }
    float space=left+span-control-18-x;
    label(name,x,cy-11,compact?15:16,ink,space,false);
    label(details,x,cy+12,13,sub,space,false);
}
static float toggle(float y,int id,SettingsIcon icon,const char *s,const char *desc,bool on) {
    row(y,icon,s,desc,44);
    float cy=y+row_h/2,x=left+span-38;
    bool hot=hitbox(id,left,y,span,row_h);
    box(x,cy-11,38,22,11,on?accent:hot?0x58585e:0x404046);
    bool light_track=on && ((accent>>8)&255)>160;
    box(x+(on?19:3),cy-8,16,16,8,light_track?0x171719:hot?0xffffff:0xf4f4f6);
    return y+row_h;
}
static float textrow(float y,int id,const char *s,const char *desc,const char *hint) {
    float width=SDL_min(span*.425f,410.f);
    row(y,IC_NONE,s,desc,width);
    field(INPUT+id,hint,left+span-width,y+row_h/2,width);
    return y+row_h;
}

static float general_page(float y) {
    y=toggle(y,MAX_START,IC_MAXIMIZE,"Start maximized","Fill the screen when the launcher opens.",draft.maximized);
    divider(y);
    y=toggle(y,TRAY,IC_TRAY,"Keep in system tray","Reopen the launcher from its tray icon.",draft.tray);
    divider(y);
    row(y,IC_PLAY,"When Minecraft starts",draft.tray?"Show or hide the launcher window.":"Keep the launcher open or quit.",compact?215:242);
    const int ids[]={ON_PLAY,CLOSE_ON_PLAY};
    const char *items[]={"Keep open",draft.tray?"Hide in tray":"Close launcher"};
    segments(ids,items,2,draft.close,y+row_h/2,compact?215:242);
    y+=row_h;
    divider(y);
    y=toggle(y,RPC,IC_CONTROLLER,"Discord Rich Presence","Share your launcher and game activity on Discord.",draft.discord);
    divider(y);
    float cy=y+row_h/2,right=left+span;
    volume_width=SDL_min(220.f,span*.34f);
    volume_start=right-volume_width-62;
    row(y,IC_VOLUME,"Forest ambience",compact?"Plays while focused.":"Plays while the launcher is focused.",volume_width+72);
    bool hot=hitbox(AMBIENCE,volume_start-10,cy-17,volume_width+20,34);
    float fill=volume_width*draft.ambience/100.f;
    box(volume_start,cy-3,volume_width,6,3,raised);
    box(volume_start,cy-3,fill,6,3,accent);
    box(volume_start+fill-7,cy-7,14,14,7,hot || down==AMBIENCE?0xffffff:ink);
    char percent[8];
    SDL_snprintf(percent,sizeof percent,"%d%%",draft.ambience);
    right_label(percent,right,cy,14,body);
    return y+row_h;
}
static float game_page(float y) {
    float right=left+span;
    y=toggle(y,FULL,IC_MAXIMIZE,"Force fullscreen","Start Minecraft in fullscreen mode.",draft.fullscreen);
    divider(y);
    row(y,IC_MONITOR,"Resolution","Game window size in pixels.",220);
    float cy=y+row_h/2;
    field(INPUT+WIDTH_PX,"Width",right-210,cy,72);
    mark(IC_X,right-132,cy,13,sub);
    field(INPUT+HEIGHT_PX,"Height",right-113,cy,72);
    action(RESET_SIZE,IC_RESET,"",right-34,cy,34,PLAIN);
    y+=row_h; divider(y);
    row(y,IC_MEMORY,"Memory","Maximum memory for Java, in MB.",120);
    field(INPUT+MEMORY,"2048",right-120,y+row_h/2,120);
    y+=row_h; divider(y);
    float gpu_w=SDL_min(span*.51f,340.f);
    row(y,IC_CHIP,"Graphics processor",span<700?"Preferred GPU for Java.":"Choose which GPU runs Minecraft.",gpu_w);
    const int ids[]={GPU,GPU_INTEGRATED,GPU_DEDICATED};
    const char *items[]={"Default","Integrated","Dedicated"};
    segments(ids,items,3,draft.gpu,y+row_h/2,gpu_w);
    y=group("Arguments",y+row_h+16);
    y=textrow(y,JVM,"JVM arguments","Quote values that contain spaces.","-XX:+UseG1GC");
    divider(y);
    y=textrow(y,GAME_ARGS,"Game arguments","Extra options for Minecraft.","Optional");
    divider(y);
    y=textrow(y,ENV_VARS,"Environment variables","Separate KEY=value pairs with spaces.","KEY=value");
    y=group("Commands",y+16);
    y=textrow(y,PRE,"Pre-launch command","Runs before Java starts.","Optional");
    divider(y);
    y=textrow(y,WRAPPER,"Wrapper command","The wrapper receives your session token.","Trusted executable only");
    divider(y);
    return textrow(y,POST,"Post-exit command","Runs after Minecraft closes.","Optional");
}

static float java_page(float y) {
    float right=left+span;
    bool tight=span<670;
    float first=tight?124:157,second=tight?121:166,third=tight?122:163;
    action(MANAGER,manager?IC_X:IC_DOWNLOAD,manager?"Close manager":tight?"Install Java":"Install manager",left,y+24,first,OUTLINE);
    action(task?STOP:DETECT_FILES,task?IC_X:IC_SCAN,task?"Stop":tight?"Detect Java":"Detect from files",left+first+8,y+24,second,OUTLINE);
    action(task?0:FOLDER,IC_FOLDER,tight?"Add folder":"Add from folder",left+first+second+16,y+24,third,OUTLINE);
    action(task?0:RESCAN,IC_REFRESH,tight?"":"Refresh",right-(tight?34:99),y+24,tight?34:99,PLAIN);
    y+=66;
    if(manager) {
        y=group("Mojang runtimes",y);
        for(int i=0;i<2;i++) {
            divider(y);
            row(y,IC_COFFEE,i?"Java 25":"Java 8",i?"Minecraft 26.4":"Minecraft 1.8",160);
            action(task?0:i?INSTALL25:INSTALL8,IC_DOWNLOAD,"Install or verify",right-156,y+row_h/2,156,OUTLINE);
            y+=row_h;
        }
        y+=20;
    }
    action(RESET_JAVA,IC_RESET,"Use automatic",right-144,y+19,144,PLAIN);
    y=group("Installed runtimes",y)+6;
    char root[1100];
    SDL_snprintf(root,sizeof root,"%sruntime/",data_root);
    for(char *p=root;*p;p++) if(*p=='\\') *p='/';
    for(int i=0;i<inventory.count;i++,y+=row_h) {
        if(y+row_h<=top || y>=bottom) continue;
        Runtime *v=&inventory.items[i];
        bool active=!SDL_strcmp(v->home,draft.field[J8_PATH]) || !SDL_strcmp(v->home,draft.field[J25_PATH]);
        bool managed=*data_root && !SDL_strncasecmp(v->home,root,SDL_strlen(root));
        bool supported=v->major==8 || v->major==25;
        char name[192];
        SDL_snprintf(name,sizeof name,"%s  %s",managed?"Mojang Java":v->vendor,v->version);
        float cy=y+row_h/2;
        divider(y);
        mark(IC_COFFEE,left,cy,20,active?accent:sub);
        label(name,left+36,cy-11,15,ink,span-160,false);
        tail_label(managed?v->home+SDL_strlen(data_root):v->home,left+36,cy+12,13,sub,span-160);
        if(active) {
            mark(IC_CHECK,right-86,cy,16,accent);
            right_label("Selected",right,cy,14,body);
        } else if(supported) action(USE_HOME+i,IC_NONE,"Select",right-82,cy,82,OUTLINE);
        else right_label("Unsupported",right,cy,13,sub);
    }
    if(!inventory.count) {
        divider(y);
        label(task?"Looking for Java...":"No runtimes found. Install Java or choose a folder.",left,y+34,14,sub,span,false);
        y+=68;
    }
    return y;
}

static void format_bytes(char *s,Uint64 n) {
    const char *suffix[]={"B","KB","MB","GB","TB"};
    double value=(double)n; int i=0;
    while(value>=1024 && i<4) { value/=1024; i++; }
    if(!n) SDL_strlcpy(s,"0 B",40);
    else SDL_snprintf(s,40,"%.1f %s",value,suffix[i]);
}
static float storage_page(float y) {
    const char *groups[]={"Assets","Libraries","Java runtimes","Minecraft instances","Launcher data"};
    Uint32 shades[]={accent,0xcacacf,0x93939d,0x64646e,0x484850};
    Uint64 total=0;
    for(int i=0;i<5;i++) total+=inventory.bytes[i];
    float right=left+span;
    char text[100],size[40];
    format_bytes(size,total);
    SDL_snprintf(text,sizeof text,"%s used",size);
    label(task==STORAGE?"Measuring storage...":text,left,y+22,20,ink,span-120,false);
    action(task?0:RESCAN,IC_REFRESH,"Refresh",right-104,y+22,104,OUTLINE);
    y+=53;
    box(left,y,span,9,3,rail);
    if(total) {
        Uint64 sum=0;
        float start=left;
        for(int i=0;i<5;i++) {
            sum+=inventory.bytes[i];
            float end=left+SDL_roundf(span*(double)sum/total);
            if(end>start) box(start,y,end-start-(sum<total?2:0),9,2,shades[i]);
            start=end;
        }
    }
    y+=25;
    float item=compact?33:43;
    for(int i=0;i<5;i++,y+=item) {
        float cy=y+item/2;
        box(left,cy-4,9,9,2,shades[i]);
        label(groups[i],left+23,cy,14,body,span-140,false);
        format_bytes(size,inventory.bytes[i]);
        right_label(size,right,cy,14,ink);
    }
    y+=14; divider(y);
    format_bytes(size,inventory.unused);
    SDL_snprintf(text,sizeof text,"%s in incomplete Java, asset and library files.",size);
    row(y,IC_TRASH,"Interrupted downloads",inventory.leftovers?text:"No incomplete downloads to remove.",118);
    action(task || !inventory.leftovers?0:CLEANUP,IC_NONE,"Clean up",right-105,y+row_h/2,105,OUTLINE);
    return y+row_h;
}
static void mini_home(SDL_Texture *trees,float x,float y,float w,float h,int theme) {
    float pitch=w/32;
    for(int i=0;i<32;i++) {
        int red=36+166*SDL_max(0.f,1.f-SDL_fabsf(i-22)/13.f);
        box(x+i*pitch,y,i==31?pitch:pitch+1,h,0,tint((red<<16)|((red/5)<<8)|(red/5+5),theme));
    }
    box(x+w*.69f,y+h*.15f,h*.08f,h*.08f,0,tint(0xffeee2,theme));
    SDL_FRect dst={x,y,w,h};
    if(trees) SDL_RenderTexture(canvas,trees,NULL,&dst);
    box(x,y,w,12,0,0x151519);
    SDL_RenderTexture(canvas,logo,NULL,&(SDL_FRect){x+4,y+1,10,10});
    for(int i=-1;i<=1;i++) box(x+w/2+i*21-7,y+5,14,2,0,i?sub:ink);
    box(x+w/2-6,y+9,12,1,0,tint(0xff353d,theme));
    draw_clearing(canvas,dst,w*.5f,h*.73f,theme,0);
    SDL_Texture *tex=profile_skin?profile_skin:skin;
    float u=h*.016f;
    int parts[][6]={{8,8,8,8,-4,0},{20,20,8,12,-4,8},{44,20,4,12,-8,8},{44,20,4,12,4,8},{4,20,4,12,-4,20},{4,20,4,12,0,20}};
    for(int i=0;i<6;i++) {
        int *p=parts[i];
        SDL_FRect src={p[0],p[1],p[2],p[3]},out={x+w/2+p[4]*u,y+h*.22f+p[5]*u,p[2]*u,p[3]*u};
        SDL_RenderTexture(canvas,tex,&src,&out);
    }
    box(x+w*.35f,y+h*.81f,w*.3f,h*.12f,2,tint(0xf33744,theme));
    box(x+w*.44f,y+h*.86f,w*.10f,2,0,0xffffff);
}

static float appearance_page(float y,SDL_Texture *trees) {
    int cols=span>=680?4:3;
    float gap=compact?12:18;
    float w=SDL_floorf((span-gap*(cols-1))/cols),h=SDL_roundf(w*.52f);
    float caption_h=compact?42:53;
    if(cols==4) h=SDL_clamp(SDL_floorf((bottom-top-8)/3)-caption_h,w*.43f,h);
    y+=10;
    for(int i=0;i<THEMES;i++) {
        float x=left+(i%cols)*(w+gap),yy=y+(i/cols)*(h+caption_h);
        if(yy+h+42<top || yy>=bottom) continue;
        bool hot=hitbox(STYLE+i,x-3,yy-3,w+6,h+caption_h-6);
        bool active=i==draft.accent;
        Uint32 c=tint(0xff4c54,i);
        if(hot || active) {
            box(x-4,yy-4,w+8,h+8,6,active?c:muted);
            box(x-2,yy-2,w+4,h+4,4,paper);
        }
        mini_home(trees,x,yy,w,h,i);
        float cy=yy+h+(compact?18:22);
        box(x,cy-5,10,10,5,c);
        label(themes[i],x+18,cy,14,hot || active?ink:body,w-36,false);
        if(active) mark(IC_CHECK,x+w-17,cy,17,c);
    }
    return y+((THEMES+cols-1)/cols)*(h+caption_h)-10;
}

// The character renderer reports its drag zone in window coordinates.
static float accounts_page(float y,float time,float scale) {
    const float h=compact?186:226;
    float center=left+(compact?66:92),start=left+(compact?158:212);
    float right=left+span;
    float text_y=y+h/2;
    label(*java_name?java_name:"Steve",start,text_y-45,24,ink,right-start,false);
    char progress[96]="Signing in...";
    int wait=worker?SDL_GetAtomicInt(&session.wait_seconds):0;
    if(worker && session.browser_login) SDL_strlcpy(progress,"Complete sign-in in your browser",sizeof progress);
    if(worker && SDL_GetAtomicInt(&session.sign_in_approved)) SDL_strlcpy(progress,"Verifying Minecraft profile...",sizeof progress);
    if(wait) SDL_snprintf(progress,sizeof progress,"Minecraft rate limit. Retrying in %ds",wait);
    label(worker?progress:account?"Microsoft account":"Signed out",start,text_y-14,14,sub,right-start,false);
    action(!worker && account_limit()?0:ADD,worker?IC_X:IC_PLUS,worker?"Cancel sign-in":account_limit()?"10 account limit reached":account?"Add Microsoft account":"Sign in with Microsoft",
           start,text_y+39,218,OUTLINE);
    if(y+h>top) {
        SDL_SetRenderScale(canvas,1,1);
        int offset=(int)((y-h*.15f)*scale);
        SDL_Rect vp={0,offset,(int)(right*scale),(int)(h*1.22f*scale)};
        SDL_SetRenderViewport(canvas,&vp);
        SDL_Rect clip={0,(int)(top*scale)-offset,vp.w,(int)((bottom-top)*scale)};
        SDL_SetRenderClipRect(canvas,&clip);
        draw_model(canvas,profile_skin?profile_skin:skin,slim_arms,profile_skin!=NULL,center*scale,vp.w,vp.h,time,false);
        SDL_SetRenderViewport(canvas,NULL);
        SDL_SetRenderScale(canvas,scale,scale);
        SDL_SetRenderClipRect(canvas,&(SDL_Rect){0,(int)top,(int)(right+25),(int)(bottom-top)});
        mark(IC_ROTATE,center-52,y+h-10,15,muted);
        label("Drag to rotate",center-31,y+h-10,12,sub,104,false);
    }
    y+=h+28;
    if((account && !worker) || parked_count) y=group("Microsoft accounts",y);
    if(account && !worker) {
        divider(y);
        row(y,IC_PERSON,java_name,session.temporary?"Active - Session only":"Active account",120);
        action(SIGN_OUT,IC_NONE,"Sign out",right-90,y+row_h/2,90,OUTLINE);
        y+=row_h;
    }
    for(int i=0;i<parked_count;i++) {
        divider(y);
        row(y,IC_PERSON,parked[i].name,parked[i].token?"Microsoft":"Saved login",190);
        action(SWITCH_USER+i,IC_NONE,"Switch",right-185,y+row_h/2,85,PLAIN);
        action(REMOVE_USER+i,IC_NONE,"Sign out",right-90,y+row_h/2,90,OUTLINE);
        y+=row_h;
    }
    return y;
}

static float history_page(float y) {
    static const char *entries[][6]={
        {"Wardrobe","Browse seven categories and try on skins in 3D.",
         "Import a PNG, choose Classic or Slim, and save favorites.",
         "Equip locally or confirm a public Java skin change."},
        {"Home clearing","Added a pixel-art clearing and a shadow beneath the character.",
         "Glowing mushrooms and the ground around Play follow your accent."},
        {"Settings","Redrew the icons and simplified all seven settings pages.",
         "Added window behavior, Discord Rich Presence and twelve Home accents.",
         "Added Java detection, installation and storage cleanup.",
         "Added memory, arguments, commands and GPU preferences.",
         "Remember Microsoft accounts using secure system storage."},
        {"Minecraft launch","Added Play for 1.8 and 26.4 with Java 8 and Java 25.",
         "Added verified downloads, progress, cancellation and separate instances."},
        {"Home and versions","Added a searchable version menu with the launcher logo.",
         "Made 1.8 the default. Added account nametags with a Steve fallback."},
        {"Character preview","Shared a draggable 3D character with idle motion across pages.",
         "The preview loads your Minecraft skin and resets on sign-out.",
         "Capped animation at 24 FPS and paused it when the window loses focus."},
        {"Native launcher","Built the C launcher with Clay, SDL3 and Dusk Forest.",
         "Added navigation, a draggable title bar and window controls.",
         "Implemented Microsoft, Xbox and Minecraft authentication in C."}
    };
    float h=compact?44:58;
    for(int i=0;i<SDL_arraysize(entries);i++) {
        bool open=expanded==i;
        bool hot=hitbox(EXPAND+i,left,y,span,h);
        mark(open?IC_DOWN:IC_RIGHT,left,y+h/2,16,hot?ink:sub);
        label(entries[i][0],left+30,y+h/2,16,open || hot?ink:body,span-190,false);
        if(!i) right_label("Current build",left+span,y+h/2,13,sub);
        y+=h;
        if(open) {
            for(int j=1;j<6 && entries[i][j];j++) {
                label(entries[i][j],left+30,y+10,span<640?13:14,body,span-30,false);
                y+=compact?25:28;
            }
            y+=16;
        }
        if(i+1<SDL_arraysize(entries)) divider(y);
    }
    return y;
}

static void sidebar(float height) {
    float gap=compact?12:16,inset=gap+11;
    box(0,base_y,rail_w,height-base_y,0,rail);
    box(rail_w-1,base_y,1,height-base_y,0,rule);
    label("Settings",inset,base_y+(short_window?28:compact?36:49),compact?20:22,ink,rail_w-2*inset,false);
    field(SEARCH,"Search",gap,base_y+(short_window?62:compact?73:93),rail_w-gap*2);
    float y=base_y+(short_window?87:compact?106:135);
    float item=short_window?31:compact?36:41;
    for(int i=0;i<7;i++) {
        if(i==MINECRAFT || i==HISTORY) {
            float pad=short_window?6:compact?10:14;
            box(inset,y+pad,rail_w-2*inset,1,0,rule);
            y+=2*pad;
        }
        bool active=section==i && !*search;
        bool hot=hitbox(NAV+i,gap,y,rail_w-2*gap,item);
        if(active || hot) box(gap,y+1,rail_w-gap*2,item-2,7,active?0x27272b:0x1c1c1f);
        mark((SettingsIcon)i,inset,y+item/2,20,active?accent:hot?ink:sub);
        label(sections[i],inset+32,y+item/2,compact?14:15,active || hot?ink:body,rail_w-inset-43,false);
        y+=item;
    }
    float back_y=(bottom+height)/2;
    bool hot=hitbox(BACK,gap,back_y-17,rail_w-gap*2,34);
    mark(IC_BACK,inset,back_y,18,hot?ink:sub);
    label("Back to Home",inset+31,back_y,14,hot?ink:sub,rail_w-inset-35,false);
}

static float search_results(float y) {
    int matches=0;
    for(int i=0;i<7;i++) if(section_matches(i)) {
        bool hot=hitbox(NAV+i,left,y,span,54);
        if(matches++) divider(y);
        mark((SettingsIcon)i,left,y+27,19,hot?accent:sub);
        label(sections[i],left+34,y+27,15,hot?ink:body,span-70,false);
        mark(IC_RIGHT,left+span-17,y+27,16,sub);
        y+=54;
    }
    if(!matches) label("No matching settings",left,y+22,15,sub,span,false);
    return y;
}

static void footer(float height) {
    float cy=(bottom+height)/2,right=left+span;
    divider(bottom);
    char progress[140];
    const char *message=notice;
    if(task) {
        const char *jobs[]={"","Refreshing Java...","Scanning local drives...","Measuring storage...","Cleaning up...","Installing Java 8","Installing Java 25"};
        message=jobs[task];
        if(task>=JAVA8) {
            SDL_snprintf(progress,sizeof progress,"%s   %d / %d",message,SDL_GetAtomicInt(&job.count),SDL_GetAtomicInt(&job.total));
            message=progress;
        }
    }
    label(message,left,cy,13,*notice?accent:sub,span-222,false);
    action(CANCEL,IC_NONE,"Cancel",right-208,cy,76,PLAIN);
    action(SAVE,IC_NONE,"Save changes",right-121,cy,121,PRIMARY);
}

void draw_options(SDL_Renderer *r,SDL_Texture *trees,int width,int h,int bar,float time) {
    canvas=r;
    float normal=SDL_max(1.f,SDL_GetWindowDisplayScale(host));
    float scale=SDL_min(width/750.f,SDL_min(h/392.f,normal));
    if(scale<=0) return;
    float w=width/scale,height=(h+bar)/scale;
    pixel_scale=scale;
    unit=scale/SDL_GetWindowPixelDensity(host);
    SDL_GetMouseState(&mousex,&mousey); mousex/=unit; mousey/=unit;
    SDL_SetRenderScale(r,scale,scale);
    base_y=bar/scale;
    compact=h/scale<556 || w<940;
    short_window=h/scale<460;
    rail_w=compact?196:SDL_roundf(SDL_clamp(w*.20f,218.f,274.f));
    float gutter=compact?(w<940?24:36):SDL_roundf(SDL_clamp(w*.053f,40.f,84.f));
    span=SDL_min(w-rail_w-2*gutter,970.f);
    left=SDL_roundf((w+rail_w-span)/2);
    top=SDL_roundf(base_y+(short_window?54:compact?68:90));
    bottom=SDL_roundf(height-(short_window?50:compact?60:76));
    row_h=short_window?65:compact?(section==GENERAL?77:68):section==GENERAL?88:76;
    if(short_window && section==GENERAL) row_h=SDL_min(row_h,SDL_floorf((bottom-top-8)/5));
    nhits=0;
    accent=tint(0xff4851,draft.accent);
    box(0,base_y,w,height-base_y+1,0,paper);
    sidebar(height);
    box(0,base_y,w,1,0,rule);
    label(*search?"Search results":sections[section],left,base_y+(short_window?28:compact?36:49),compact?23:28,ink,span,false);
    SDL_Rect clip={0,(int)top,(int)w,(int)(bottom-top)};
    SDL_SetRenderClipRect(r,&clip);
    clipping=true;
    float y=top-scroll;
    if(*search) y=search_results(y);
    else switch(section) {
        case GENERAL:y=general_page(y);break;
        case RUNTIMES:y=java_page(y);break;
        case DISK:y=storage_page(y);break;
        case APPEARANCE:y=appearance_page(y,trees);break;
        case MINECRAFT:y=game_page(y);break;
        case ACCOUNTS:y=accounts_page(y,time,scale);break;
        case HISTORY:y=history_page(y);break;
    }
    clipping=false;
    SDL_SetRenderClipRect(r,NULL);
    max_scroll=SDL_max(0.f,y+scroll-bottom+8);
    scroll=SDL_min(scroll,max_scroll);
    if(max_scroll>0) {
        float track=bottom-top;
        thumb_h=SDL_max(24.f,track*track/(max_scroll+track));
        thumb_y=top+scroll*(track-thumb_h)/max_scroll;
        bool hot=hitbox(SCROLL_HANDLE,w-20,top,20,track) || down==SCROLL_HANDLE;
        box(w-12,thumb_y,hot?6:4,thumb_h,3,hot?0x686871:0x3e3e44);
    }
    footer(height);
    SDL_SetRenderScale(r,1,1);
}
