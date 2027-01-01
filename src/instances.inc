#include "../vendor/cJSON.h"
// Card IDs retain their Play picker index even when search hides earlier cards.
enum { INST_REDACTED, INST_CUSTOM, INST_MODPACK, INST_SEARCH, INST_NEW, INST_CARD };
static struct {
    SDL_Window *window;
    SDL_FRect bounds[INST_CARD+SDL_arraysize(versions)];
    int tab,down;
    bool typing;
    char filter[120];
} instances={.down=-1};

void blur_instances(void)
{
    if(instances.typing) SDL_StopTextInput(instances.window);
    instances.typing=false;
    instances.down=-1;
}

#include "instance_library.inc"

static void destroy_instances(void)
{
    clear_library();
    blur_instances();
    clear_scenery();
    SDL_zero(instances);
    instances.down=-1;
}

static int instance_hit(float x,float y)
{
    float d=SDL_GetWindowPixelDensity(instances.window);
    SDL_FPoint p={x*d,y*d};
    for(int i=0;i<(int)SDL_arraysize(instances.bounds);i++)
        if(SDL_PointInRectFloat(&p,&instances.bounds[i])) return i;
    return -1;
}

static bool instance_event(const SDL_Event *e)
{
    if((*instances.filter || instances.tab!=INST_REDACTED) && library_event(e)) return true;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) blur_instances();
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        if(e->button.button!=SDL_BUTTON_LEFT) return false;
        int id=instance_hit(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if(id!=INST_SEARCH) blur_instances();
            else if(!instances.typing) instances.typing=SDL_StartTextInput(instances.window);
            instances.down=id;
            return id>=0;
        }
        int start=instances.down;
        instances.down=-1;
        if(start<0) return false;
        if(start==id) {
            if(id==INST_NEW) new_instance();
            if(id<INST_SEARCH) {
                instances.tab=id;
                instances.filter[0]=0;
                library.first=0;
            }
            if(id>=INST_CARD && can_select_version()) select_version(id-INST_CARD);
        }
        return true;
    }
    if(!instances.typing) return false;
    size_t n=SDL_strlen(instances.filter);
    bool paste=e->type==SDL_EVENT_KEY_DOWN && e->key.key==SDLK_V && (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI));
    if(e->type==SDL_EVENT_TEXT_INPUT || paste) {
        char *clipboard=paste?SDL_GetClipboardText():NULL;
        const char *text=paste?clipboard:e->text.text;
        while(text && *text) {
            const char *start=text;
            Uint32 ch=SDL_StepUTF8(&text,NULL);
            size_t bytes=(size_t)(text-start);
            if(n+bytes>=sizeof instances.filter) break;
            if(ch<32 || ch==127) continue;
            SDL_memcpy(instances.filter+n,start,bytes);
            n+=bytes;
        }
        SDL_free(clipboard);
        instances.filter[n]=0;
        library.first=0;
        return true;
    }
    if(e->type!=SDL_EVENT_KEY_DOWN) return false;
    if(e->key.key==SDLK_ESCAPE || e->key.key==SDLK_DELETE) {
        instances.filter[0]=0;
        library.first=0;
        blur_instances();
    } else if(e->key.key==SDLK_BACKSPACE && n) {
        do { n--; } while(n && (instances.filter[n]&0xc0)==0x80);
        instances.filter[n]=0;
        library.first=0;
    } else if(e->key.key==SDLK_RETURN) blur_instances();
    return true;
}

static SDL_FRect screen_bounds(SDL_FRect b) {
    return (SDL_FRect){b.x*pixel_scale,b.y*pixel_scale,b.w*pixel_scale,b.h*pixel_scale};
}
static bool version_hot(SDL_FRect b) {
    return SDL_GetMouseFocus()==instances.window && SDL_PointInRectFloat(&(SDL_FPoint){mousex,mousey},&b);
}
static void selected_mark(float x,float y) {
    box(x-12,y-12,24,24,accent);
    mark(IC_CHECK,x-8,y,16,0x100e17);
}
static void version_card(SDL_FRect b,int i) {
    bool active=!*prefs.instance_id && prefs.version_index==i;
    bool hot=version_hot(b);
    instances.bounds[INST_CARD+i]=screen_bounds(b);
    box(b.x,b.y+snap(4),b.w,b.h,0x100e18);
    instance_panel(b,active?accent:hot?0xaaa7bc:0x575361,hot?0x282532:0x191822,active);
    SDL_FRect icon=aligned((SDL_FRect){b.x+22,b.y+43,52,52});
    SDL_RenderTexture(canvas,logo,NULL,&icon);
    instance_text(versions[i],b.x+88,b.y+58,30,ink,152,TEXT_LEFT);
    instance_text("Redacted Client",b.x+89,b.y+88,15,0xcac6d5,175,TEXT_LEFT);
    if(active) selected_mark(b.x+b.w-27,b.y+27);
}
static void local_card(SDL_FRect b,const LocalInstance *entry,bool builtin,bool active) {
    bool hot=version_hot(b);
    instance_panel(b,active?accent:hot?0x928ba2:0x514c5d,hot?0x292734:0x191822,active);
    float cy=b.y+b.h/2;
    SDL_FRect icon=aligned((SDL_FRect){b.x+17,cy-20,40,40});
    if(builtin) SDL_RenderTexture(canvas,logo,NULL,&icon);
    else {
        box(b.x+15,cy-22,44,44,entry->pack?0x352d4e:0x203841);
        mark(entry->pack?IC_LAYERS:IC_CUBE,b.x+25,cy,24,entry->pack?0xc2a8ff:0x86d9dc);
    }
    instance_text(entry->name,b.x+74,cy-12,18,ink,b.w-(active?127:91),TEXT_LEFT);
    instance_text(entry->description,b.x+74,cy+13,15,0xc3becf,b.w-91,TEXT_LEFT);
    if(active) selected_mark(b.x+b.w-27,cy-11);
}
static void draw_library(float x,float y,float width) {
    local_instance_count();
    SDL_zero(library.bounds);
    library.more=false;
    int matched=0;
    int builtins=(int)SDL_arraysize(versions);
    float card_w=(width-32)/3;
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
        library.visible[k]=i<0?-version-1:i+1;
        SDL_FRect b=aligned((SDL_FRect){x+(k%3)*(card_w+16),y+(k/3)*102,card_w,88});
        library.bounds[k]=screen_bounds(b);
        bool active=i<0?(!*prefs.instance_id && prefs.version_index==version):!strcmp(entry->dir,prefs.instance_id);
        local_card(b,entry,i<0,active);
    }
    if(!matched) {
        const char *empty=*instances.filter?"No matching instances":
            instances.tab==INST_CUSTOM?"No custom instances yet":"No modpacks installed";
        box(x,y,width,114,0x191822);
        mark(*instances.filter?IC_SEARCH:instances.tab==INST_CUSTOM?IC_CUBE:IC_LAYERS,x+width/2-14,y+38,28,card_dim);
        instance_text(empty,x,y+78,17,body,width,TEXT_CENTER);
    } else {
        if(library.more || library.first) instance_text("Scroll to browse",x+width-148,y+315,15,body,148,TEXT_CENTER);
        if(!*instances.filter) instance_text("Right-click to manage",x,y+315,15,body,230,TEXT_LEFT);
    }
}
static void draw_instances(SDL_Renderer *r,int width,int y,float scale) {
    canvas=r;
    instances.window=SDL_GetRenderWindow(r);
    pixel_scale=scale;
    SDL_SetRenderScale(canvas,scale,scale);
    float w=width/scale,base=y/scale;
    float content=snap(SDL_min(w-80,1180.f)),x=snap((w-content)/2),right=x+content;
    SDL_GetMouseState(&mousex,&mousey);
    float density=SDL_GetWindowPixelDensity(instances.window);
    mousex*=density/scale;
    mousey*=density/scale;
    clipping=false;
    accent=tint(0xff5665,prefs.accent);
    SDL_zero(instances.bounds);
    SDL_SetRenderDrawColor(canvas,9,10,19,75);
    SDL_RenderFillRect(canvas,&(SDL_FRect){0,base,w,570});
    instance_text("Versions",x,base+53,36,ink,340,TEXT_LEFT);
    SDL_FRect button=aligned((SDL_FRect){right-186,base+31,186,44});
    instances.bounds[INST_NEW]=screen_bounds(button);
    Uint32 fill=version_hot(button)?mix_rgb(accent,0xffffff,.22f):accent;
    box(button.x,button.y+snap(3),button.w,button.h,0x130f18);
    box(button.x,button.y,button.w,button.h,fill);
    mark(IC_PLUS,button.x+19,base+53,21,0x120e18);
    instance_text("New instance",button.x+47,base+53,17,0x120e18,137,TEXT_LEFT);
    box(x,snap(base+94),content,1/pixel_scale,0x675966);
    const char *tabs[]={"Redacted","Custom","Modpack"};
    box(x,snap(base+114),snap(346),snap(46),0x16141e);
    for(int i=0;i<INST_SEARCH;i++) {
        SDL_FRect b=aligned((SDL_FRect){x+5+112*i,base+119,112,36});
        instances.bounds[i]=screen_bounds(b);
        bool selected=i==instances.tab && !*instances.filter;
        bool hot=version_hot(b);
        if(selected || hot) box(b.x,b.y,b.w,b.h,selected?0x393545:0x272430);
        if(selected) box(b.x+snap(16),b.y+b.h-2/pixel_scale,b.w-snap(32),2/pixel_scale,accent);
        instance_text(tabs[i],b.x,base+137,17,selected||hot?ink:0xbcb8c6,b.w,TEXT_CENTER);
    }
    SDL_FRect search_box=aligned((SDL_FRect){right-307,base+115,307,44});
    instances.bounds[INST_SEARCH]=screen_bounds(search_box);
    instance_panel(search_box,instances.typing?accent:version_hot(search_box)?muted:0x575361,0x15141d,false);
    mark(IC_SEARCH,right-291,base+137,19,card_dim);
    float typed_width=instance_text(*instances.filter?instances.filter:"Search for instance",
        right-261,base+137,17,*instances.filter?ink:card_dim,241,TEXT_TAIL);
    if(!*instances.filter) typed_width=0;
    if(instances.typing && SDL_GetTicks()%1000<550)
        box(snap(right-261+typed_width+2),snap(base+127),1/scale,snap(20),ink);
    if(*instances.filter || instances.tab!=INST_REDACTED) draw_library(x,base+184,content);
    else {
        float card_w=(content-18)/2;
        for(int i=0;i<2;i++) version_card(aligned((SDL_FRect){x+i*(card_w+18),base+184,card_w,138}),i);
    }
    SDL_SetRenderScale(canvas,1,1);
}
