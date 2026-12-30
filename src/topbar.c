#include "topbar.h"
#include <SDL3_ttf/SDL_ttf.h>
#define CLAY_IMPLEMENTATION
#include "../vendor/clay.h"

#include "model.h"
#include "play.h"
#include "pages.inc"
#include "game.h"
#include "inventory.h"
#include "launch.inc"
static void *arena;
enum { TAB_HOME, TAB_VERSION, TAB_WARDROBE, TAB_SHOP, TAB_COUNT };
static const int tab_page[TAB_COUNT]={HOME,HOME,WARDROBE,SHOP};
static const char *names[]={"Home","Version","Wardrobe","Shop","Microsoft login"};
static SDL_Texture *logo,*labels[SDL_arraysize(names)],*versions_title;

// Store depth in viewport heights so resizing preserves the current position.
static struct {
    float depth,from,target,elapsed;
    bool moving;
    int pixels;
} home_scroll;

static void scroll_home(float target,bool animate)
{
    dismiss_play_controls();
    home_scroll.from=home_scroll.depth;
    home_scroll.target=target;
    home_scroll.elapsed=0;
    home_scroll.moving=animate && home_scroll.depth!=target;
    if(!home_scroll.moving) home_scroll.depth=target;
}

bool home_scrolling(void) { return page==HOME && home_scroll.moving; }

int home_offset(int height,float frame_seconds)
{
    if(home_scroll.moving) {
        home_scroll.elapsed+=frame_seconds;
        float t=SDL_min(1.f,home_scroll.elapsed/.6f);
        float ease=t*t*(3-2*t);
        home_scroll.depth=home_scroll.from+(home_scroll.target-home_scroll.from)*ease;
        if(t>=1) {
            home_scroll.depth=home_scroll.target;
            home_scroll.moving=false;
        }
    }
    home_scroll.pixels=(int)SDL_roundf(height*home_scroll.depth);
    return home_scroll.pixels;
}

static void select_tab(int tab,bool from_home)
{
    select_page(tab_page[tab]);
    scroll_home(tab==TAB_VERSION?1.f:0.f,from_home && page==HOME);
}

void show_versions(void)
{
    select_tab(TAB_VERSION,false);
}

static int active_tab(void)
{
    if(page==HOME) {
        float depth=home_scroll.moving?home_scroll.target:home_scroll.depth;
        return depth>=.5f?TAB_VERSION:TAB_HOME;
    }
    if(page==WARDROBE) return TAB_WARDROBE;
    if(page==SHOP) return TAB_SHOP;
    return -1;
}

bool init_bar(SDL_Renderer *r, SDL_Surface *icon)
{
    if (!TTF_Init() || !init_play(r)) return false;
    init_nametags();
    logo=SDL_CreateTextureFromSurface(r,icon);
    if (!logo) return false;
    for(int i=0;i<SDL_arraysize(names);i++) {
        labels[i]=caption(r,names[i],i==TAB_COUNT?28:29);
        if(!labels[i]) return false;
    }
    versions_title=caption(r,"Versions",80);
    if(!versions_title) return false;
    shop_title=caption(r,"Come back later",52);
    SDL_Surface *atlas=skin_default();
    if(!atlas) return false;
    skin=SDL_CreateTextureFromSurface(r,atlas);
    SDL_DestroySurface(atlas);
    if(!skin || !shop_title) return false;
    SDL_SetTextureScaleMode(skin,SDL_SCALEMODE_NEAREST);
    uint32_t bytes=Clay_MinMemorySize();
    arena=SDL_malloc(bytes);
    return arena && Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(bytes,arena),
                                   (Clay_Dimensions){1250,56},(Clay_ErrorHandler){0});
}

static void shutdown_options(void);
static void shutdown_creator(void);
static void close_account_menu(void);
static void clear_device_prompt(void);
void destroy_bar(void)
{
    shutdown_creator();
    if(head_worker) {
        SDL_SetAtomicInt(&head_job.cancel,1);
        SDL_WaitThread(head_worker,NULL);
        head_worker=NULL;
        auth_clear(&head_job);
    }
    head_count=0;
    close_account_menu();
    clear_device_prompt();
    shutdown_install();
    wardrobe_destroy();
    stop_account();
    shutdown_options();
    destroy_play();
    destroy_clearing();
    destroy_nametags();
    SDL_DestroyTexture(skin);
    SDL_DestroyTexture(shop_title);
    SDL_DestroyTexture(versions_title);
    SDL_free(arena);
    SDL_DestroyTexture(logo);
    for (int i=0;i<SDL_arraysize(labels);i++) SDL_DestroyTexture(labels[i]);
    if (TTF_WasInit()) TTF_Quit();
}

#define BOX(w,h) {CLAY_SIZING_FIXED(w),CLAY_SIZING_FIXED(h)}
#define CENTER {CLAY_ALIGN_X_CENTER,CLAY_ALIGN_Y_CENTER}
static void picture(SDL_Texture *texture,float w,float h)
{
    CLAY({.layout={.sizing=BOX(w,h)},.image={.imageData=texture}}) {}
}

// Store Clay bounds in window coordinates so native hit testing stays independent of rendering.
enum { NONE, MINIMIZE, MAXIMIZE, CLOSE, LOGO, LOGIN, FIRST_TAB, COUNT=FIRST_TAB+TAB_COUNT };
static SDL_FRect bounds[COUNT];
static float bar_height;
static int pressed;
#include <string.h>
static int button_at(float x,float y);
#include "options.inc"
#include "account_menu.inc"
#include "creator.inc"

static int button_at(float x,float y)
{
    SDL_FPoint point={x,y};
    for(int i=1;i<COUNT;i++)
        if(SDL_PointInRectFloat(&point,&bounds[i])) return i;
    return NONE;
}

SDL_HitTestResult SDLCALL bar_hit_test(SDL_Window *window,const SDL_Point *p,void *data)
{
    if(creator.open) return SDL_HITTEST_NORMAL;
    if(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN) return SDL_HITTEST_NORMAL;
    (void)data;
    if(p->y>=0 && p->y<bar_height && !button_at(p->x,p->y))
        return SDL_HITTEST_DRAGGABLE;
    return SDL_HITTEST_NORMAL;
}

static void toggle_maximize(SDL_Window *window)
{
    SDL_SetWindowFullscreen(window,!(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN));
}

bool handle_bar_event(SDL_Window *window,const SDL_Event *e)
{
    if(device_event(window,e)) return true;
    if(creator.open && creator_event(window,e)) return true;
    if(account_menu_event(window,e)) return true;
    if(wardrobe_event(window,e,page==WARDROBE,&session,worker!=NULL)) return true;
    if(options_event(window,e)) return true;
    bool pointer=e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP;
    bool header=pointer && e->button.y<bar_height;
    if(header && page==HOME) dismiss_play_controls();
    if(page==HOME && home_scroll.depth>0 && !home_scroll.moving && !header && instance_event(e)) return true;
    bool surface=page==HOME && home_scroll.depth<1 && !header;
    bool play_key=e->type==SDL_EVENT_KEY_DOWN && active_tab()!=TAB_HOME;
    if(surface && !home_scroll.moving && !play_key && play_event(e)) {
        if(play_popup_open() && home_scroll.depth>0) {
            home_scroll.depth=home_scroll.target=0;
            home_scroll.pixels=0;
        }
        PlayRequest request=take_play_request();
        if(request) request_play(window,request);
        return true;
    }
    if(page==HOME && e->type==SDL_EVENT_MOUSE_WHEEL && e->wheel.y) {
        if(play_popup_open()) return true;
        float delta=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
        scroll_home(SDL_clamp(home_scroll.depth-delta*.12f,0.f,1.f),false);
        return true;
    }
    if(surface || page==WARDROBE || e->type==SDL_EVENT_MOUSE_BUTTON_UP ||
       e->type==SDL_EVENT_WINDOW_FOCUS_LOST) model_event(e);
    if(e->type==SDL_EVENT_KEY_DOWN && !e->key.repeat) {
        if(e->key.key==SDLK_ESCAPE) select_tab(TAB_HOME,false);
        if(page==HOME && e->key.key==SDLK_PAGEDOWN) scroll_home(1,true);
        if(page==HOME && e->key.key==SDLK_PAGEUP) scroll_home(0,true);
        if(e->key.key==SDLK_F11) toggle_maximize(window);
    }
    if(e->type==SDL_EVENT_WINDOW_MAXIMIZED && !(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN)) {
        SDL_RestoreWindow(window);
        SDL_SetWindowFullscreen(window,true);
    }
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) pressed=NONE;
    if(e->type!=SDL_EVENT_MOUSE_BUTTON_DOWN && e->type!=SDL_EVENT_MOUSE_BUTTON_UP) return true;
    if(e->button.button!=SDL_BUTTON_LEFT) return true;
    int target=button_at(e->button.x,e->button.y);
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        pressed=target;
        // Some window managers deliver double-clicks directly to the application.
        if(!target && e->button.y<bar_height && e->button.clicks==2) toggle_maximize(window);
    } else {
        int start=pressed;
        pressed=NONE;
        if(start==target) {
            if(target==CLOSE) return close_window(window);
            if(target==LOGO && !wardrobe_uploading()) {
                if(page==WARDROBE) wardrobe_leave();
                scroll_home(0,false);
                open_options(window,0);
            }
            if(target>=FIRST_TAB) select_tab(target-FIRST_TAB,page==HOME);
            if(target==LOGIN && !installer && !wardrobe_uploading()) {
                if(worker || (!account && !parked_count)) login(window);
                else if(can_change_account()) open_account_menu();
            }
            if(target==MINIMIZE) SDL_MinimizeWindow(window);
            if(target==MAXIMIZE) toggle_maximize(window);
        }
    }
    return true;
}

static int symbols[4];
static void symbol(int i,float w,float h)
{
    CLAY({.layout={.sizing=BOX(w,h)},.image={.imageData=&symbols[i]}}) {}
}

static void layout_header(float w)
{
    float nav=20*TAB_COUNT+4*(TAB_COUNT-1);
    for(int i=0;i<TAB_COUNT;i++) nav+=labels[i]->w*.5f;
    // At minimum width, use the spare space after the logo to keep tabs legible.
    float right=SDL_max((w-nav)*.5f,268.f);
    float login=SDL_min(1.f,(right-128)/(39+labels[TAB_COUNT]->w*.5f));

    CLAY({.layout={.sizing=BOX(w,56),.childAlignment=CENTER}}) {
        CLAY({.layout={.sizing=BOX(w-nav-right,56),.padding={.left=10},.childAlignment={.y=CLAY_ALIGN_Y_CENTER}}}) {
            CLAY({.id=CLAY_IDI("Button",LOGO),.layout={.sizing=BOX(42,42),.childAlignment=CENTER}}) { picture(logo,38,38); }
        }
        CLAY({.layout={.sizing=BOX(nav,56),.childAlignment=CENTER,.childGap=4}}) {
            for(int i=0;i<TAB_COUNT;i++) {
                float tw=labels[i]->w*.5f;
                CLAY({.id=CLAY_IDI("Button",FIRST_TAB+i),.layout={.sizing=BOX(tw+20,34),.childAlignment=CENTER}}) {
                    picture(labels[i],tw,labels[i]->h*.5f);
                }
            }
        }
        CLAY({.layout={.sizing=BOX(right,56),.padding={.right=8},.childAlignment={CLAY_ALIGN_X_RIGHT,CLAY_ALIGN_Y_CENTER}}}) {
            if(account && !worker) {
                CLAY({.id=CLAY_IDI("Button",LOGIN),.layout={.sizing=BOX(64,42)}}) {}
            } else {
                CLAY({.id=CLAY_IDI("Button",LOGIN),.layout={.sizing=BOX((39+labels[TAB_COUNT]->w*.5f)*login,34),.childAlignment=CENTER,.childGap=(uint16_t)SDL_roundf(8*login)}}) {
                    if(!account) symbol(0,15*login,15*login);
                    picture(labels[TAB_COUNT],labels[TAB_COUNT]->w*.5f*login,labels[TAB_COUNT]->h*.5f*login);
                }
            }
            CLAY({.layout={.sizing=BOX(4,1)}}) {}
            for(int i=1;i<=3;i++) {
                CLAY({.id=CLAY_IDI("Button",i),.layout={.sizing=BOX(36,34),.childAlignment=CENTER}}) { symbol(i,12,12); }
            }
        }
    }
}

static Clay_RenderCommandArray layout(float w,float h)
{
    Clay_SetLayoutDimensions((Clay_Dimensions){w,h});
    Clay_BeginLayout();
    CLAY({.layout={.sizing=BOX(w,h),.layoutDirection=CLAY_TOP_TO_BOTTOM}}) {
        layout_header(w);
        if(page==HOME) layout_play(h-56);
    }
    return Clay_EndLayout();
}

bool poll_account(SDL_Window *window)
{
    bool created=poll_creator();
    if(wardrobe_poll(&session)) {
        apply_profile(SDL_GetRenderer(window),&session);
        changed=true;
    }
    update_account(window);
    poll_options(window);
    if(account_menu.open && !can_change_account()) close_account_menu();
    bool capes_updated=wardrobe_capes(account && !worker?&session:NULL);
    bool heads_updated=poll_heads();
    bool prompt_changed=device_active()!=(device_label!=NULL);
    if(prompt_changed && device_label) clear_device_prompt();
    return update_launch(window) || changed || capes_updated || heads_updated || prompt_changed || created;
}

bool draw_ui(SDL_Renderer *r,int width,int height,int scene_height)
{

    if(changed) {
        if(!account || worker) {
            SDL_Texture *label=caption(r,status,28);
            if(!label) return false;
            SDL_DestroyTexture(labels[TAB_COUNT]);
            labels[TAB_COUNT]=label;
        }
        changed=false;
    }
    float s=height/56.f,w=width/s;
    const SDL_FColor shade[]={{25/255.f,9/255.f,12/255.f,1},{16/255.f,17/255.f,19/255.f,1},{38/255.f,12/255.f,14/255.f,1}};
    SDL_Vertex v[6]={0};
    for(int i=0;i<6;i++) {
        v[i].position=(SDL_FPoint){(i/2)*width*.5f,(i%2)*height};
        v[i].color=shade[i/2];
        if(page==SETTINGS) v[i].color=(SDL_FColor){16/255.f,16/255.f,18/255.f,1};
        else if(prefs.accent && i/2!=1) {
            Uint32 c=tint(i/2?0x260c0e:0x19090c,prefs.accent);
            v[i].color=(SDL_FColor){(c>>16)/255.f,((c>>8)&255)/255.f,(c&255)/255.f,1};
        }
    }
    int idx[]={0,1,2,2,1,3,2,3,4,4,3,5};
    Clay_RenderCommandArray commands=layout(w,56+scene_height/s);
    if(page==HOME) {
        int offset=home_scroll.pixels;
        if(offset<scene_height) draw_play(r,s,logo,offset);
        if(offset>0) {
            int y=height+scene_height-offset;
            draw_underground(r,width,y,scene_height,prefs.accent);
            float unit=SDL_min(width/1100.f,scene_height/570.f);
            float pad=SDL_roundf(40*unit);
            SDL_FRect title={pad,y+SDL_roundf(28*unit),versions_title->w*.5f*unit,versions_title->h*.5f*unit};
            SDL_FRect shadow=title;
            shadow.y+=3*unit;
            SDL_SetTextureColorMod(versions_title,25,12,23);
            SDL_RenderTexture(r,versions_title,NULL,&shadow);
            SDL_SetTextureColorMod(versions_title,255,255,255);
            SDL_RenderTexture(r,versions_title,NULL,&title);
            draw_instances(r,logo,width,y,unit);
        }
    }
    if (!SDL_RenderGeometry(r,NULL,v,6,idx,12)) return false;
    int tab=active_tab();
    SDL_Window *window=SDL_GetRenderWindow(r);
    float density=SDL_GetWindowPixelDensity(window);
    float unit=s/density;
    bar_height=height/density;
    for(int j=1;j<COUNT;j++) {
        Clay_BoundingBox box=Clay_GetElementData(CLAY_IDI("Button",j)).boundingBox;
        bounds[j]=(SDL_FRect){box.x*unit,box.y*unit,box.width*unit,box.height*unit};
    }
    float mx,my;
    SDL_GetMouseState(&mx,&my);
    int hover=button_at(mx,my);
    if(SDL_GetMouseFocus()==window && hover!=NONE && hover<COUNT) {
        SDL_FRect b=bounds[hover];
        SDL_FRect face={b.x*density,b.y*density,b.w*density,b.h*density};
        if(hover==CLOSE) SDL_SetRenderDrawColor(r,197,27,40,pressed==hover?185:255);
        else SDL_SetRenderDrawColor(r,255,255,255,pressed==hover?45:24);
        SDL_RenderFillRect(r,&face);
    }
    for(int i=0;i<commands.length;i++) {
        Clay_RenderCommand *cmd=Clay_RenderCommandArray_Get(&commands,i);
        if(cmd->commandType!=CLAY_RENDER_COMMAND_TYPE_IMAGE) continue;
        void *data=cmd->renderData.image.imageData;
        Clay_BoundingBox b=cmd->boundingBox;
        SDL_FRect d={SDL_roundf(b.x*s),SDL_roundf(b.y*s),SDL_roundf(b.width*s),SDL_roundf(b.height*s)};
        SDL_SetRenderDrawColor(r,223,223,228,255);
        if(data==symbols) {
            SDL_Color tiles[]={{242,80,34,255},{127,186,0,255},{0,164,239,255},{255,185,0,255}};
            float u=d.w/15;
            for(int j=0;j<4;j++) {
                SDL_Color c=tiles[j];
                SDL_SetRenderDrawColor(r,c.r,c.g,c.b,255);
                SDL_FRect tile={d.x+(j%2)*8*u,d.y+(j/2)*8*u,7*u,7*u};
                SDL_RenderFillRect(r,&tile);
            }
        } else if(data==symbols+1) {
            d.y+=d.h/2; d.h=s;
            SDL_RenderFillRect(r,&d);
        } else if(data==symbols+2) {
            if(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN) {
                SDL_FRect front={d.x,d.y+3*s,9*s,9*s};
                SDL_RenderRect(r,&front);
                SDL_RenderLine(r,d.x+3*s,d.y,d.x+12*s-1,d.y);
                SDL_RenderLine(r,d.x+12*s-1,d.y,d.x+12*s-1,d.y+9*s-1);
                SDL_RenderLine(r,d.x+3*s,d.y,d.x+3*s,d.y+2*s);
                SDL_RenderLine(r,d.x+10*s,d.y+9*s-1,d.x+12*s-1,d.y+9*s-1);
            } else SDL_RenderRect(r,&d);
        } else if(data==symbols+3) {
            SDL_RenderLine(r,d.x,d.y,d.x+d.w-1,d.y+d.h-1);
            SDL_RenderLine(r,d.x,d.y+d.h-1,d.x+d.w-1,d.y);
        } else {
            if(!SDL_RenderTexture(r,data,NULL,&d)) return false;
            if(tab>=0 && data==labels[tab]) {
                float u=b.width*s*2/labels[tab]->w;
                SDL_FRect line={SDL_roundf(d.x+(d.w-22*u)/2),SDL_roundf(height/2.f+14*u),22*u,3*u};
                Uint32 linecolor=tint(0xff353d,prefs.accent);
                SDL_SetRenderDrawColor(r,linecolor>>16,linecolor>>8,linecolor,255);
                SDL_RenderFillRect(r,&line);
            }
        }
    }
    canvas=r;
    if(account && !worker) {
        float x=bounds[LOGIN].x*density;
        draw_head(profile_skin?profile_skin:cached_head,x+24*s,height*.5f,SDL_roundf(34*s));
        mark(IC_DOWN,x+43*s,height*.5f,16*s,body);
    }
    if(account_menu.open) draw_account_menu(width,height,scene_height,density,mx,my);
    if(creator.open) draw_creator(width,height+scene_height,density);
    if(device_active()) draw_device_prompt(width,height,scene_height,density,mx,my);
    return true;
}

