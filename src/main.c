#include "play.h"
#include "catalog.h"
#include "topbar.h"
#include "auth.h"
#include "settings.h"
#include "game.h"
#include "inventory.h"
extern SDL_Surface *launcher_icon;
#include <SDL3/SDL_main.h>
#include <SDL3_image/SDL_image.h>

typedef struct { float x, y, phase, speed; int size; } Mote;
static Mote dust[320];

static bool draw(SDL_Renderer *r, SDL_Texture *pines, float time,float frame_seconds)
{
    int w,h;
    if (!SDL_GetRenderOutputSize(r,&w,&h)) return false;
    SDL_SetRenderDrawColor(r,36,10,16,255);
    SDL_RenderClear(r);
    int bar=(int)SDL_roundf(52*SDL_GetWindowDisplayScale(SDL_GetRenderWindow(r)));
    bar=SDL_clamp(bar,1,SDL_min(w*52/640,h-1));

    h-=bar;
    if(current_page()==SETTINGS) {
        draw_options(r,pines,w,h,bar,time);
        return draw_ui(r,w,bar,h);
    }
    int offset=current_page()==HOME?home_offset(h,frame_seconds):0;
    if(offset==h) return draw_ui(r,w,bar,h);
    SDL_Rect scene={0,bar-offset,w,h};
    if(!SDL_SetRenderViewport(r,&scene)) return false;
    // V1 home gradient, expressed as adjacent pairs of triangles.
    bool wardrobe=current_page()==WARDROBE;
    const float clearing[]={0,.12f,.25f,.41f,.56f,1};
    const int sky[]={0x240a10,0x55121d,0x71151c,0xd32a2e,0x39131c,0x240a10};
    const float stops[] = {0,.25f,.40f,.55f,.80f,1};
    const int colors[] = {0x240a10,0x55121d,0x39131c,0x71151c,0xd32a2e,0x88111b};
    SDL_Vertex vertices[12] = {0};
    int indices[30];
    for (int i=0;i<6;i++) {
        int c=tint(wardrobe?sky[i]:colors[i],prefs.accent), n=2*i;
        for (int j=0;j<2;j++) {
            vertices[n+j].position=(SDL_FPoint){(wardrobe?clearing[i]:stops[i])*w,j*h};
            vertices[n+j].color=(SDL_FColor){(c>>16)/255.f,((c>>8)&255)/255.f,(c&255)/255.f,1};
        }
        if (i<5) {
            int quad[]={n,n+1,n+2,n+2,n+1,n+3};
            SDL_memcpy(indices+i*6,quad,sizeof quad);
        }
    }
    if (!SDL_RenderGeometry(r,NULL,vertices,12,indices,30)) return false;

    const int sizes[]={78,68,58,46}, alpha[]={13,24,60,255};
    float unit=SDL_min(w/1000.f,h/544.f);
    for (int i=0;i<4;i++) {
        float s=SDL_roundf(sizes[i]*unit/2);
        SDL_FRect square={SDL_roundf(w*(wardrobe?.397f:.712f))-s,SDL_roundf(h*.167f)-s,s*2,s*2};
        Uint32 moon=tint(0xffdfd5,prefs.accent);
        SDL_SetRenderDrawColor(r,moon>>16,moon>>8,moon,alpha[i]);
        SDL_RenderFillRect(r,&square);
    }
    if (!SDL_RenderTexture(r,pines,NULL,NULL)) return false;
    int count=SDL_clamp(w*h/3750,16,320);
    Uint32 particle=tint(0xffe5f2,prefs.accent);
    for (int i=0;i<count;i++) {
        Mote m=dust[i];
        float x=m.x*w+7*SDL_sinf(time*.35f+m.phase);
        float y=SDL_fmodf(m.y*(h+8)+time*m.speed,h+8)-4;
        SDL_FRect pixel={SDL_roundf(x),SDL_roundf(y),m.size,m.size};
        SDL_SetRenderDrawColor(r,particle>>16,particle>>8,particle,72+42*(m.size-2));
        SDL_RenderFillRect(r,&pixel);
    }
    draw_page(r,w,h,time);
    return SDL_SetRenderViewport(r,NULL) && draw_ui(r,w,bar,h);
}

static SDL_Surface *asset(const char *file)
{
    char *path=NULL;
    if (SDL_asprintf(&path,"%sassets/%s",SDL_GetBasePath(),file)<0) return NULL;
    SDL_Surface *image=IMG_Load(path);
    SDL_free(path);
    return image;
}

int main(int argc,char **argv)
{
    bool preview=argc>=2 && !SDL_strcmp(argv[1],"--preview");
    SDL_Window *window=NULL;
    SDL_Renderer *renderer=NULL;
    SDL_Texture *trees=NULL;
    int result=1;
    if (!auth_init()) return 1;
    if (!SDL_Init(SDL_INIT_VIDEO)) goto done;
    bool small_preview=preview && argc>3 && !SDL_strcmp(argv[3],"small");
    window=SDL_CreateWindow("Redacted Client V2",small_preview?640:1250,small_preview?360:680,
        SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
        (preview ? SDL_WINDOW_HIDDEN : 0));
    if(!window) goto done;
#ifdef _WIN32
    renderer=SDL_CreateRenderer(window,"direct3d11");
#else
    renderer=SDL_CreateRenderer(window,"gpu");
#endif
    if(!renderer) renderer=SDL_CreateRenderer(window,NULL);
    if(!renderer) goto done;
    if(preview) SDL_Log("Renderer: %s",SDL_GetRendererName(renderer));
    SDL_SetWindowMinimumSize(window,640,360);
    SDL_Surface *icon=asset("redactedclienticon.png");
    if (!icon || !init_bar(renderer,icon)) {
        SDL_DestroySurface(icon);
        goto done;
    }
    {
        SDL_SetWindowIcon(window,icon);
        launcher_icon=icon;
    }
    load_settings(window);
    init_catalog_key();
    restore_instance();
    if(!preview) {
        enable_server_icons();
        restore_accounts(window);
    }
    // Preview a palette without writing to the user's settings.
    if(preview && argc>3) for(int i=0;i<THEMES;i++)
        if(!SDL_strcasecmp(argv[argc-1],themes[i])) prefs.accent=i;
    if(!preview && prefs.maximized) SDL_SetWindowFullscreen(window,true);
    SDL_Surface *image=asset("dusk-pines.png");
    if (!image) goto done;
    trees=SDL_CreateTextureFromSurface(renderer,image);
    SDL_DestroySurface(image);
    if (!trees) goto done;
    SDL_SetTextureScaleMode(trees,SDL_SCALEMODE_NEAREST);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_srand(507);
    for (int i=0;i<320;i++) {
        dust[i]=(Mote){SDL_randf(),SDL_randf(),SDL_randf()*6.283185f,3+6*SDL_randf(),2+SDL_rand(3)};
    }
    if (!preview && !SDL_SetWindowHitTest(window,bar_hit_test,NULL))
        SDL_Log("Native title-bar dragging unavailable: %s",SDL_GetError());
    float time=0;
    if(preview && argc>2 && !SDL_strcmp(argv[2],"versions")) show_versions();
    if(preview && argc>2 && !SDL_strcmp(argv[2],"wardrobe")) {
        select_page(WARDROBE);
    }
    if(preview && argc>2 && !SDL_strncmp(argv[2],"settings",8)) open_options(window,SDL_atoi(argv[2]+8));
    if(preview) while(task) { SDL_Delay(10); check_inventory(window); }
    Uint64 last=0;
    bool dirty=true;
    for (;;) {
        if(!preview) desktop_tick(window);
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST || e.type==SDL_EVENT_WINDOW_MINIMIZED ||
               e.type==SDL_EVENT_WINDOW_HIDDEN) update_ambience(false,launcher_volume());
            if(e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED && close_window(window)) continue;
            if (!handle_bar_event(window,&e) || e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                result=0;
                goto done;
            }
            dirty=true;
        }
        // Keep sign-in completion and refresh independent of rendering.
        if (poll_account(window)) dirty=true;
        SDL_WindowFlags flags=SDL_GetWindowFlags(window);
        bool minimized=(flags&(SDL_WINDOW_MINIMIZED|SDL_WINDOW_HIDDEN))!=0;
        bool active=!minimized && (flags&SDL_WINDOW_INPUT_FOCUS);
        if(!preview) update_ambience(active,launcher_volume());
        Uint64 now=SDL_GetTicksNS();
        if (!active) last=0;
        if (!preview && (minimized || (!active && !dirty))) {
            SDL_WaitEventTimeout(NULL,250);
            continue;
        }
        Uint64 interval=SDL_NS_PER_SECOND/(home_scrolling()?60:24);
        if (active && last && now-last<interval) {
            SDL_WaitEventTimeout(NULL,(int)((interval-(now-last)+999999)/1000000));
            continue;
        }
        float frame_seconds=last?(now-last)*1e-9f:0;
        if (active) {
            time+=SDL_min(frame_seconds,.1f);
            last=now;
        }
        dirty=false;
        if (!draw(renderer,trees,time,frame_seconds)) goto done;
        if (preview) {
            SDL_Surface *frame=SDL_RenderReadPixels(renderer,NULL);
            if (!frame) goto done;
            result=IMG_SavePNG(frame,"preview.png") ? 0 : 1;
            SDL_DestroySurface(frame);
            break;
        }
        if (!SDL_RenderPresent(renderer)) goto done;
    }
done:
    stop_ambience();
    if (result) SDL_Log("Launcher error: %s",SDL_GetError());
    if (window && !preview) SDL_SetWindowHitTest(window,NULL,NULL);
    restore_gpu();
    desktop_quit();
    SDL_DestroySurface(launcher_icon);
    destroy_bar();
    SDL_DestroyTexture(trees);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    auth_quit();
    SDL_Quit();
    return result;
}
