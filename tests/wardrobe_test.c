#include "../src/wardrobe.h"
#include "../src/skins.h"
#include "../src/settings.h"
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_image/SDL_image.h>
#include <stdio.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"Wardrobe line %d: %s (%s)\n",__LINE__,#x,SDL_GetError()); return 1; } } while(0)

static SDL_Window *w;
static SDL_Renderer *r;
static SDL_Texture *fallback;
static Account session;

static bool send_key(SDL_Keycode k,bool ctrl)
{
    SDL_Event e;
    SDL_zero(e);
    e.type=SDL_EVENT_KEY_DOWN;
    e.key.key=k;
    if(ctrl) e.key.mod=SDL_KMOD_CTRL;
    return wardrobe_event(w,&e,true,&session,false);
}

static bool click(float x,float y)
{
    SDL_Event e;
    SDL_zero(e);
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button=SDL_BUTTON_LEFT;
    e.button.x=x;
    e.button.y=y+52;
    if(!wardrobe_event(w,&e,true,&session,false)) return false;
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;
    return wardrobe_event(w,&e,true,&session,false);
}

static SkinPreview show(bool wardrobe)
{
    SkinPreview model=wardrobe_model(r,fallback,NULL,false,false,wardrobe);
    if(wardrobe) draw_wardrobe(r,1100,570,269.5f,false);
    return model;
}

int main(void)
{
    CHECK(SDL_Init(SDL_INIT_VIDEO) && TTF_Init());
    CHECK(SDL_CreateWindowAndRenderer("Wardrobe",1100,622,SDL_WINDOW_HIDDEN,&w,&r));
    CHECK(SDL_SetRenderViewport(r,&(SDL_Rect){0,52,1100,570}));
    SDL_snprintf(data_root,sizeof data_root,"wardrobe-fixture-%llu/",(unsigned long long)SDL_GetTicksNS());
    SDL_PathInfo info;
    CHECK(!SDL_GetPathInfo(data_root,&info) && SDL_CreateDirectory(data_root));
    SDL_Surface *s=skin_default();
    CHECK(s && s->w==64 && s->h==32);
    fallback=SDL_CreateTextureFromSurface(r,s);
    CHECK(fallback && show(true).texture==fallback);
    // Expand 64x32 skins for upload and verify both mirrored limbs.
    CHECK(SDL_WriteSurfacePixel(s,7,20,11,22,33,255));
    CHECK(SDL_WriteSurfacePixel(s,47,20,44,55,66,255));
    size_t size=0;
    char *bytes=skin_encode(s,&size);
    SDL_Surface *modern=skin_decode(bytes,size);
    CHECK(modern && modern->h==64 && modern->w==64);
    Uint8 red,green,blue,a;
    CHECK(SDL_ReadSurfacePixel(modern,20,52,&red,&green,&blue,&a) && red==11 && blue==33);
    CHECK(SDL_ReadSurfacePixel(modern,36,52,&red,&green,&blue,&a) && red==44 && blue==66);
    CHECK(!skin_decode(bytes,15) && !skin_decode(bytes,1048577));
    SDL_free(bytes);
    char path[1150];
    SDL_snprintf(path,sizeof path,"%sOak.png",data_root);
    CHECK(IMG_SavePNG(modern,path));
    SDL_DestroySurface(modern);
    SDL_Event drop;
    SDL_zero(drop);
    drop.type=SDL_EVENT_DROP_FILE;
    drop.drop.data=path;
    CHECK(wardrobe_event(w,&drop,true,&session,false));
    SkinPreview test=show(true);
    CHECK(test.texture!=fallback && test.texture->h==64 && show(false).texture==fallback);
    CHECK(click(1045,519) && show(true).slim); // Slim
    CHECK(click(887,201)); // Star the second tile
    CHECK(click(1012,148)); // Favorites
    show(true);
    CHECK(click(640,245) && show(true).slim);
    CHECK(click(1012,148));
    show(true);
    CHECK(click(269,500)); // Equip on Home
    CHECK(show(false).slim && show(false).texture==test.texture);
    CHECK(!send_key(SDLK_DELETE,false));
    wardrobe_destroy();
    CHECK(show(false).slim && show(false).texture!=fallback);
    SkinLibrary stored={0};
    CHECK(skins_open(&stored) && stored.count==3 && stored.local==2 && stored.items[2].star);
    CHECK(stored.items[2].slim && !skins_remove(&stored,2));
    SDL_free(stored.items);
    // Every category must navigate by click and Tab, including the wrap to Skins.
    show(true);
    for(int i=1;i<7;i++) {
        CHECK(click(598+74*i,80));
        show(true);
        CHECK(!send_key(SDLK_F,true));
    }
    CHECK(send_key(SDLK_TAB,false) && send_key(SDLK_F,true));
    SDL_Event text;
    SDL_zero(text);
    text.type=SDL_EVENT_TEXT_INPUT;
    text.text.text="def";
    CHECK(wardrobe_event(w,&text,true,&session,false) && send_key(SDLK_RETURN,false));
    CHECK(show(true).texture==fallback && show(false).texture!=fallback);
    CHECK(send_key(SDLK_RETURN,false) && show(false).texture==fallback);
    CHECK(send_key(SDLK_F,true) && send_key(SDLK_ESCAPE,false));
    show(true);
    CHECK(click(812,245) && send_key(SDLK_DELETE,false));
    show(true);
    CHECK(send_key(SDLK_ESCAPE,false) && show(true).texture!=fallback);
    CHECK(send_key(SDLK_DELETE,false) && send_key(SDLK_RETURN,false));
    CHECK(show(true).texture==fallback);
    CHECK(SDL_GetPathInfo(path,&info)); // Original PNG is untouched.
    SDL_zero(stored);
    CHECK(skins_open(&stored) && stored.count==2 && stored.local==0);
    SDL_free(stored.items);
    CHECK(IMG_SavePNG(s,path));
    CHECK(wardrobe_event(w,&drop,true,&session,false));
    CHECK(show(true).texture->h==32 && !click(1045,519));
    session.skin_png=skin_encode(s,&session.skin_size);
    SDL_strlcpy(session.name,"Explorer",sizeof session.name);
    SDL_DestroySurface(s);
    // Profile changes require a separate confirmation, which can be cancelled.
    wardrobe_profile_changed();
    wardrobe_model(r,fallback,fallback,false,true,true);
    draw_wardrobe(r,1100,570,269.5f,false);
    CHECK(click(865,519)); // Save a local copy of the active profile
    SDL_zero(stored);
    CHECK(skins_open(&stored) && stored.count==4 && !SDL_strcmp(stored.items[3].name,"Explorer"));
    SDL_free(stored.items);
    draw_wardrobe(r,1100,570,269.5f,false);
    CHECK(click(804,236) && send_key(SDLK_RETURN,false));
    draw_wardrobe(r,1100,570,269.5f,false);
    CHECK(send_key(SDLK_ESCAPE,false) && !wardrobe_uploading());
    auth_clear(&session);
    wardrobe_profile_changed();
    show(true);
    // Exercise scrolling past the texture cache limit and returning to the top.
    for(int i=0;i<20;i++) CHECK(wardrobe_event(w,&drop,true,&session,false));
    SDL_Event wheel;
    SDL_zero(wheel);
    wheel.type=SDL_EVENT_MOUSE_WHEEL;
    for(int i=0;i<16;i++) {
        wheel.wheel.y=i<8?-1:1;
        CHECK(wardrobe_event(w,&wheel,true,&session,false));
        CHECK(show(true).texture->h==32);
    }
    for(int i=0;i<THEMES;i++) {
        prefs.accent=i;
        draw_wardrobe(r,640,308,156.8f,false);
    }
    wardrobe_destroy();
    SDL_zero(stored);
    CHECK(skins_open(&stored) && stored.count==24);
    for(int i=stored.count-1;i>=SKIN_IMPORTED;i--) CHECK(skins_remove(&stored,i));
    SDL_free(stored.items);
    CHECK(SDL_RemovePath(path));
    SDL_snprintf(path,sizeof path,"%swardrobe/library.json",data_root);
    CHECK(SDL_RemovePath(path));
    SDL_snprintf(path,sizeof path,"%swardrobe",data_root);
    CHECK(SDL_RemovePath(path) && SDL_RemovePath(data_root));
    SDL_DestroyTexture(fallback);
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(w);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
