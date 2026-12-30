// Pixel icons and responsive layout share one set of scene coordinates for drawing and input.
enum { STAR=CATEGORIES, MAGNIFY, PLUS, CHECK, TRASH, CROSS, UP, DOWN, DROP, FILLED };
static const Uint16 icons[][12]={
    {0x000,0x39c,0x666,0xc03,0x801,0xe07,0x204,0x204,0x204,0x204,0x3fc}, // shirt
    {0x1f8,0x30c,0x204,0x204,0x204,0x406,0x402,0x402,0x803,0x871,0x78e}, // cape
    {0x000,0x3fc,0x204,0x3fc,0x204,0x294,0x294,0x204,0x234,0x204,0x3fc},
    {0x0f0,0x090,0x3fc,0x204,0x606,0x606,0x3fc,0x204,0x2f4,0x204,0x3fc},
    {0,0,0,0x0f0,0xf9f,0x891,0x891,0xf9f,0x0f0},
    {0,0x318,0x528,0x528,0x738,0x444,0x462,0x431,0x7ff,0x401,0x7ff},
    {0,0x3f0,0x218,0x28c,0x206,0x303,0x181,0x0c2,0x064,0x038,0x010},
    {0x060,0x090,0x090,0x108,0xf0f,0x402,0x204,0x108,0x264,0x294,0x30c},
    {0,0x3c0,0x420,0x810,0x810,0x810,0x420,0x3e0,0x030,0x018,0x00c,0x006},
    {0,0x060,0x060,0x060,0x060,0x7fe,0x7fe,0x060,0x060,0x060,0x060},
    {0,0,0x003,0x006,0x00c,0xc18,0x630,0x360,0x1c0,0x080},
    {0x0f0,0x090,0x7fe,0x204,0x294,0x294,0x294,0x294,0x294,0x204,0x204,0x3fc},
    {0,0x402,0x204,0x108,0x090,0x060,0x060,0x090,0x108,0x204,0x402},
    {0,0,0,0x060,0x0f0,0x198,0x30c,0x606,0x402},
    {0,0,0,0x402,0x606,0x30c,0x198,0x0f0,0x060},
    {0x060,0x060,0x060,0x060,0x666,0x36c,0x1f8,0x0f0,0x060,0x801,0x801,0xfff},
    {0x060,0x0f0,0x0f0,0x1f8,0xfff,0x7fe,0x3fc,0x1f8,0x3fc,0x39c,0x30c}
};

typedef struct { char text[160]; int size; SDL_Texture *texture; } Label;
static Label labels[64];
static int next_label;
static TTF_Font *fonts[2];
static float scale,origin,density,mx,my;
static Uint32 accent,contrast,soft;
static const Uint32 white=0xf5f3f6,sub=0xaba9b6,line=0x37343f,dim=0x706d7b;

static void release_ui(void)
{
    for(int i=0;i<SDL_arraysize(labels);i++) {
        SDL_DestroyTexture(labels[i].texture);
        SDL_zero(labels[i]);
    }
    for(int i=0;i<2;i++) { TTF_CloseFont(fonts[i]); fonts[i]=NULL; }
}

static SDL_Texture *label(const char *text,int size)
{
    if(!text || !*text) return NULL;
    for(int i=0;i<SDL_arraysize(labels);i++)
        if(labels[i].size==size && !SDL_strcmp(labels[i].text,text)) return labels[i].texture;
    int bold=size>=15;
    if(!fonts[bold]) {
        char file[1200];
        SDL_snprintf(file,sizeof file,"%sassets/Inter-%s.ttf",SDL_GetBasePath(),bold?"SemiBold":"Medium");
        fonts[bold]=TTF_OpenFont(file,2*size);
    }
    TTF_Font *font=fonts[bold];
    if(!font) return NULL;
    TTF_SetFontSize(font,2*size);
    SDL_Surface *s=TTF_RenderText_Blended(font,text,0,(SDL_Color){255,255,255,255});
    if(!s) return NULL;
    Label *entry=&labels[next_label++%SDL_arraysize(labels)];
    SDL_DestroyTexture(entry->texture);
    entry->texture=SDL_CreateTextureFromSurface(renderer,s);
    SDL_DestroySurface(s);
    entry->size=size;
    SDL_strlcpy(entry->text,text,sizeof entry->text);
    return entry->texture;
}

static void text(const char *str,float x,float y,float width,int size,Uint32 color,bool center)
{
    SDL_Texture *t=label(str,size);
    if(!t || width<=0) return;
    float w=SDL_min(t->w/2,width);
    SDL_FRect src={0,0,w*2,t->h};
    SDL_FRect dst={SDL_roundf(scale*(x+(center?(width-w)/2:0))),SDL_roundf(scale*(y-t->h/4)),w*scale,t->h*scale/2};
    SDL_SetTextureColorMod(t,color>>16,color>>8,color);
    SDL_RenderTexture(renderer,t,&src,&dst);
}

static void rect(float x,float y,float w,float h,Uint32 color,Uint8 alpha)
{
    float l=SDL_roundf(x*scale),t=SDL_roundf(y*scale);
    SDL_FRect d={l,t,SDL_roundf((x+w)*scale)-l,SDL_roundf((y+h)*scale)-t};
    SDL_SetRenderDrawColor(renderer,color>>16,color>>8,color,alpha);
    SDL_RenderFillRect(renderer,&d);
}

// Two stepped corners echo the Play control, without allocating per-widget masks.
static void box(float x,float y,float w,float h,Uint32 color)
{
    rect(x+3,y,w-6,2,color,255);
    rect(x,y+2,w,h-4,color,255);
    rect(x+3,y+h-2,w-6,2,color,255);
}

static void icon(int id,float cx,float cy,float size,Uint32 color)
{
    float d=SDL_max(1.f/scale,size/12);
    float x=cx-d*6,y=cy-d*6;
    for(int j=0;j<12;j++) {
        int bits=icons[id][j];
        for(int i=0;i<12;) {
            if(!(bits&(0x800>>i))) { i++; continue; }
            int start=i++;
            while(i<12 && (bits&(0x800>>i))) i++;
            rect(x+start*d,y+j*d,d*(i-start),d,color,255);
        }
    }
}

static bool control(int action,float x,float y,float width,float height)
{
    if(!action || hit_count>=SDL_arraysize(hits)) return false;
    hits[hit_count].action=action;
    hits[hit_count++].bounds=(SDL_FRect){x*scale/density,(origin+y*scale)/density,
        width*scale/density,height*scale/density};
    return mx>=x && mx<x+width && my>=y && my<y+height;
}

static void button(int id,const char *label,int glyph,float x,float y,float w,float h,bool primary)
{
    bool hot=control(id,x,y,w,h);
    Uint32 color=primary?contrast:white;
    box(x,y,w,h,primary?accent:hot?0x403d49:0x282630);
    if(hot) rect(x+3,y+1,w-6,h-2,pressed==id?0:0xffffff,pressed==id?42:19);
    if(glyph>=0) icon(glyph,x+20,y+h/2,15,color);
    text(label,x+(glyph>=0?18:0),y+h/2,w-(glyph>=0?18:0),15,color,true);
}

static void card(int i,float x,float y,float w,float h)
{
    int action=TILE+2*i;
    bool hot=control(action,x,y,w,h);
    bool active=chosen==i;
    SkinItem *item=&lib.items[i];
    box(x,y,w,h,active?accent:hot?0x67636f:line);
    float edge=active?2:1;
    box(x+edge,y+edge,w-2*edge,h-2*edge,0x1c1b22);
    float pic=h-36;
    // A small pool of reflected light keeps the model's silhouette readable.
    rect(x+edge,y+edge+2,w-2*edge,pic-2,accent,active?26:hot?17:6);
    rect(x+w*.29f,y+pic-12,w*.42f,5,0x080811,150);
    rect(x+w*.34f,y+pic-14,w*.32f,9,0x080811,110);
    SDL_Texture *t=texture(i);
    if(t) {
        bool slim=active?selected_slim:i==wearing?worn_slim:item->slim;
        draw_thumbnail(renderer,t,slim,i!=SKIN_DEFAULT,
            (SDL_FRect){(x+w*.15f)*scale,(y+8)*scale,w*.7f*scale,(pic-15)*scale});
    } else text("Unavailable",x,y+pic/2,w,14,sub,true);
    if(i==wearing) {
        box(x+8,y+8,21,21,accent);
        icon(CHECK,x+18.5f,y+19,13,contrast);
    }
    bool star_hot=control(action+1,x+w-37,y,37,36);
    icon(item->star?FILLED:STAR,x+w-19,y+19,17,item->star?soft:star_hot?white:sub);
    text(item->name,x+8,y+h-18,w-16,15,active?white:sub,true);
}

static void drop_tile(float x,float y,float w,float h)
{
    bool hot=control(IMPORT,x,y,w,h);
    Uint32 edge=hot?soft:0x4d4956;
    for(int dx=3;dx<w-4;dx+=10) {
        rect(x+dx,y,6,1,edge,255);
        rect(x+dx,y+h-1,6,1,edge,255);
    }
    for(int dy=3;dy<h-4;dy+=10) {
        rect(x,y+dy,1,6,edge,255);
        rect(x+w-1,y+dy,1,6,edge,255);
    }
    icon(DROP,x+w/2,y+h/2-23,24,hot?soft:sub);
    text(w>230?"Drop a skin here":"Drop a PNG",x,y+h/2+9,w,15,hot?white:sub,true);
    text(w>230?"64 x 64 or 64 x 32 PNG":"64 x 64  /  64 x 32",x,y+h/2+31,w,13,sub,true);
}

static void gallery(float x,float w,float h,bool busy)
{
    float toolbar=130,top=183,bottom=h-90;
    float field=w-128;
    bool hot=control(SEARCH,x,toolbar,field,36);
    box(x,toolbar,field,36,searching?accent:hot?0x544e58:line);
    box(x+1,toolbar+1,field-2,34,0x14141b);
    icon(MAGNIFY,x+19,toolbar+18,16,sub);
    text(query[0]?query:"Search skins",x+37,toolbar+18,field-68,14,*query?white:sub,false);
    if(searching && SDL_GetTicks()/550%2==0) {
        SDL_Texture *t=label(query,14);
        rect(x+37+(t?SDL_min(t->w/2+2,field-68):0),toolbar+10,1.5f,16,soft,255);
    }
    if(query[0]) {
        bool clear=control(CLEAR,x+field-33,toolbar,33,36);
        icon(CROSS,x+field-17,toolbar+18,14,clear?white:sub);
    }
    hot=control(STARRED,x+field+10,toolbar,118,36);
    box(x+field+10,toolbar,118,36,stars?tint(0x59212d,prefs.accent):hot?0x35323a:0x232229);
    icon(stars?FILLED:STAR,x+field+30,toolbar+18,16,stars?soft:sub);
    text("Favorites",x+field+46,toolbar+18,80,14,stars?white:sub,false);

    float gap=10,area=bottom-top;
    rows=SDL_clamp((int)((area+gap)/153),1,4);
    int slots=total+(!stars && !query[0] && total%3!=0);
    int max_row=SDL_max(0,(total+2)/3-rows);
    first_row=SDL_clamp(first_row,0,max_row);
    float cw=(w-gap*2-(max_row?20:0))/3;
    float ch=SDL_min(223.f,(area+gap)/rows-gap);
    if(slots<=3) { rows=1; ch=SDL_min(236.f,area); }
    for(int k=0;k<rows*3;k++) {
        int n=first_row*3+k;
        float xx=x+(k%3)*(cw+gap),yy=top+(k/3)*(ch+gap);
        if(n<total) card(results[n],xx,yy,cw,ch);
        else if(n<slots) drop_tile(xx,yy,total==1?2*cw+gap:cw,ch);
    }
    if(!total && !slots) {
        icon(stars?STAR:MAGNIFY,x+w/2,top+area/2-21,28,dim);
        text(stars && !query[0]?"Star a skin to save it here":"No matching skins",x,top+area/2+18,w,16,sub,true);
    }
    if(max_row) {
        float track=area-58,thumb=track*rows/(rows+max_row);
        bool prev=control(PREV,x+w-20,top,24,26),next=control(NEXT,x+w-20,bottom-26,24,26);
        icon(UP,x+w-7,top+11,13,prev?white:sub);
        icon(DOWN,x+w-7,bottom-11,13,next?white:sub);
        rect(x+w-9,top+29,4,track,line,255);
        rect(x+w-9,top+29+(track-thumb)*first_row/max_row,4,thumb,accent,255);
    }

    rect(x,h-77,w,1,line,255);
    float right=x+w-153;
    text(lib.items[chosen].name,x,h-51,w-(chosen==SKIN_PROFILE?265:199),17,white,false);
    if(chosen==SKIN_PROFILE && online && !busy)
        button(SAVE_COPY,"Save copy",-1,right-105,h-68,94,34,false);
    if(removable()) {
        hot=control(REMOVE,right-40,h-68,32,34);
        icon(TRASH,right-24,h-51,16,hot?0xff7074:sub);
    }
    box(right,h-68,153,34,0x26252e);
    for(int i=0;i<2;i++) {
        bool disabled=i && lib.items[chosen].legacy;
        float bx=right+2+i*81,bw=i?68:81;
        bool hover=control(disabled?0:CLASSIC+i,bx,h-66,bw,30);
        if(i==selected_slim || hover) box(bx,h-66,bw,30,i==selected_slim?0x484452:line);
        text(i?"Slim":"Classic",bx,h-51,bw,14,disabled?dim:i==selected_slim?white:sub,true);
    }
    bool notice=SDL_GetTicks()<until;
    const char *status=lib.readonly?"Could not read the library. Changes are disabled.":
        uploader?"Updating your Minecraft profile...":busy?"Waiting for Microsoft sign-in...":notice?message:
        signed_in?"Equipping changes your public Minecraft Java skin.":"Signed out. Equipped skins appear on Home only.";
    text(status,x,h-20,w,13,notice?soft:sub,false);
}

static void confirmation(float x,float w,float h)
{
    hit_count=0;
    bool remove=dialog==DELETE_SKIN;
    rect(x,0,w,h,0x040408,202);
    float width=SDL_min(w-44,410.f),y=h/2-92;
    x+=(w-width)/2;
    box(x,y,width,184,line);
    box(x+1,y+1,width-2,182,0x1d1b23);
    text(remove?"Remove this skin?":"Change your public skin?",x+20,y+30,width-40,20,white,false);
    text(lib.items[chosen].name,x+20,y+65,width-40,16,soft,false);
    text(remove?"Only the launcher's copy will be removed.":"This updates your Minecraft Java profile.",
        x+20,y+91,width-40,14,sub,false);
    button(NO,"Cancel",-1,x+width-242,y+124,98,40,false);
    button(YES,remove?"Remove":"Equip",-1,x+width-130,y+124,110,40,true);
}

static void cape_gallery(float x,float w,float h,float center,bool busy)
{
    if(!signed_in || busy || !capes.loaded || !capes.count) {
        float y=(h+114)*.5f;
        icon(CAPES,x+w/2,y-35,45,soft);
        const char *status=busy?"Waiting for Microsoft sign-in...":!signed_in?
            "Sign in to see your Minecraft capes.":!capes.loaded?"Loading capes...":"No capes on this Java profile.";
        text(status,x,y+18,w,16,sub,true);
        return;
    }
    float top=133,bottom=h-67,gap=10,area=bottom-top;
    int total_rows=capes.count/3+1;
    capes.rows=SDL_min(total_rows,SDL_clamp((int)((area+gap)/151),1,4));
    int max_row=total_rows-capes.rows;
    capes.first=SDL_clamp(capes.first,0,max_row);
    float cw=(w-gap*2-(max_row?20:0))/3;
    float ch=SDL_min(223.f,(area+gap)/capes.rows-gap);
    for(int k=0;k<capes.rows*3;k++) {
        int index=capes.first*3+k;
        if(index>capes.count) break;
        float xx=x+(k%3)*(cw+gap),yy=top+(k/3)*(ch+gap);
        bool selected=index==capes.selected;
        bool hot=control(CAPE_TILE+index,xx,yy,cw,ch);
        float edge=selected?2:1;
        box(xx,yy,cw,ch,selected?accent:hot?0x67636f:line);
        box(xx+edge,yy+edge,cw-2*edge,ch-2*edge,0x1c1b22);
        rect(xx+edge,yy+edge+2,cw-2*edge,ch-38,accent,selected?26:hot?17:6);
        SDL_Texture *cape=index?capes.textures[index-1]:NULL;
        if(cape) {
            float size=SDL_floorf(SDL_min((ch-55)/16,(cw-28)/10)*scale);
            float unit=cape->w/64.f;
            SDL_FRect src={CAPE_OUTER_U*unit,unit,10*unit,16*unit};
            SDL_FRect dst={SDL_roundf((xx+cw/2)*scale-5*size),
                SDL_roundf((yy+(ch-36)/2)*scale-8*size),10*size,16*size};
            SDL_RenderTexture(renderer,cape,&src,&dst);
        } else icon(index?CAPES:CROSS,xx+cw/2,yy+(ch-36)/2,34,dim);
        if(index==capes.active) {
            box(xx+8,yy+8,21,21,accent);
            icon(CHECK,xx+18.5f,yy+19,13,contrast);
        }
        text(index?capes.items[index-1].name:"No cape",xx+8,yy+ch-18,cw-16,15,selected?white:sub,true);
    }
    if(max_row) {
        bool up=control(CAPE_PREV,x+w-18,top,18,28);
        bool down=control(CAPE_NEXT,x+w-18,bottom-28,18,28);
        icon(UP,x+w-9,top+14,13,up?white:sub);
        icon(DOWN,x+w-9,bottom-14,13,down?white:sub);
        float track=area-60,thumb=track*capes.rows/total_rows;
        rect(x+w-11,top+30,4,track,line,255);
        rect(x+w-11,top+30+(track-thumb)*capes.first/max_row,4,thumb,accent,255);
    }
    bool applied=capes.selected==capes.active;
    bool enabled=!applied && !uploader;
    button(enabled?CAPE_EQUIP:0,uploader?"Updating...":applied?"Equipped":capes.selected?"Equip cape":"Remove cape",
        applied?CHECK:-1,center/scale-81,.877f*h-21,162,42,enabled);
    rect(x,h-55,w,1,line,255);
    bool notice=SDL_GetTicks()<until;
    text(uploader?"Updating your Minecraft profile...":notice?message:"Equipping changes your Minecraft Java cape.",
        x,h-28,w,13,notice?soft:sub,false);
}

void draw_wardrobe(SDL_Renderer *r,int w,int h,float center,bool busy)
{
    if(!lib.count) return;
    SDL_Rect viewport;
    SDL_GetRenderViewport(r,&viewport);
    origin=viewport.y;
    density=SDL_GetWindowPixelDensity(window);
    float fit=SDL_min(w/905.f,h/411.f);
    scale=SDL_max(.1f,SDL_min(fit,SDL_max(.76f,SDL_min(w/1100.f,h/570.f))));
    float width=w/scale,height=h/scale;
    float left=SDL_roundf(w*.49f)/scale,span=width-left;
    float inner=SDL_min(690.f,span-44),x=left+(span-inner)/2;
    SDL_GetMouseState(&mx,&my);
    mx=mx*density/scale;
    my=(my*density-origin)/scale;
    if(SDL_GetMouseFocus()!=window) mx=my=-1;
    hit_count=0;
    accent=tint(0xff4249,prefs.accent);
    soft=tint(0xff8681,prefs.accent);
    contrast=(accent>>16)*24+((accent>>8)&255)*66+(accent&255)*10>15300?0x110e15:white;
    rect(left,0,span,height,0x101017,247);
    rect(left,0,1,height,line,255);
    text("Wardrobe",x,34,inner-154,26,white,false);
    if(category==SKINS) button(IMPORT,"Import PNG",PLUS,x+inner-141,15,141,38,true);
    rect(x,114,inner,1,line,255);
    float slot=inner/CATEGORIES;
    for(int i=0;i<CATEGORIES;i++) {
        float a=x+slot*i;
        bool hot=control(CATEGORY+i,a,61,slot,54);
        if(hot) box(a+1,60,slot-2,52,0x24232b);
        icon(i,a+slot/2,75,21,i==category?soft:hot?white:sub);
        text(sections[i],a,99,slot,i==NAMETAGS && slot<69?11:13,i==category?white:sub,true);
        if(i==category) rect(a+3,112,slot-6,3,accent,255);
    }
    if(category==SKINS) {
        gallery(x,inner,height,busy);
        bool applied=equipped();
        bool enabled=!applied && !busy && !uploader && texture(chosen);
        float y=.877f*height;
        button(enabled?EQUIP:0,uploader?"Updating...":applied?"Equipped":"Equip skin",
            applied?CHECK:-1,center/scale-81,y-21,162,42,enabled);
        if(dialog) confirmation(left,span,height);
    } else if(category==CAPES) {
        cape_gallery(x,inner,height,center,busy);
    } else {
        float y=(height+114)*.5f;
        icon(category,x+inner/2,y-46,45,soft);
        text(sections[category],x,y+8,inner,22,white,true);
        text("No items in this category yet",x,y+41,inner,15,sub,true);
    }
}
