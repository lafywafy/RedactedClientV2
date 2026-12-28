#include "../src/model.h"
#include "../src/pages.inc"
#include <stdio.h>
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"failed at %d: %s\n",__LINE__,SDL_GetError());return 1;} } while(0)

const char *selected_version(void) { return "1.8"; }

static bool sample(SDL_Renderer *r,int x,int y,SDL_Color *c)
{
    SDL_Surface *frame=SDL_RenderReadPixels(r,&(SDL_Rect){x,y,1,1});
    if(!frame) return false;
    bool ok=SDL_ReadSurfacePixel(frame,0,0,&c->r,&c->g,&c->b,&c->a);
    SDL_DestroySurface(frame);
    return ok;
}

// Draw at one screen pixel per terrain pixel. The ground must stay fixed
// under the character as the caps pulse and the user changes accents.
static int check_clearing(SDL_Renderer *r)
{
    SDL_Color caps[THEMES],shadow,path,sky,first,later;
    SDL_FRect bounds={0,0,320,160};
    for(int i=0;i<THEMES;i++) {
        SDL_SetRenderDrawColor(r,0,0,0,255);
        SDL_RenderClear(r);
        draw_clearing(r,bounds,160,122,i,0);
        CHECK(sample(r,86,112,&caps[i]));
        CHECK(sample(r,160,122,&shadow) && sample(r,160,117,&path));
        CHECK(shadow.r+shadow.g+shadow.b < path.r+path.g+path.b);
        CHECK(sample(r,160,40,&sky) && !sky.r && !sky.g && !sky.b);
        if(!i) CHECK(sample(r,86,106,&first));
    }
    CHECK(caps[0].r>caps[0].b && caps[5].b>caps[5].r);
    CHECK(caps[8].r==caps[8].g && caps[8].g==caps[8].b);
    SDL_SetRenderDrawColor(r,0,0,0,255);
    SDL_RenderClear(r);
    draw_clearing(r,bounds,160,122,0,1);
    CHECK(sample(r,86,106,&later) && later.r>first.r);
    // Moving the player to the Wardrobe position must only translate the cap.
    SDL_SetRenderDrawColor(r,0,0,0,255);
    SDL_RenderClear(r);
    draw_clearing(r,bounds,83,131,0,0);
    SDL_Color wardrobe;
    CHECK(sample(r,9,121,&wardrobe));
    CHECK(wardrobe.r==caps[0].r && wardrobe.g==caps[0].g && wardrobe.b==caps[0].b);
    // At one screen pixel per texel, sample the sign rim and the cat's scarf.
    for(int i=0;i<THEMES;i++) {
        draw_home_details(r,320,160,122,i,1);
        SDL_Color rim,scarf;
        CHECK(sample(r,40,81,&rim) && sample(r,266,107,&scarf));
        if(i==0) CHECK(rim.r>rim.b && scarf.r>scarf.b);
        if(i==5) CHECK(rim.b>rim.r && scarf.b>scarf.r);
        if(i==8) CHECK(rim.r==rim.g && rim.g==rim.b && scarf.r==scarf.g && scarf.g==scarf.b);
    }
    return 0;
}

// Count the horizontal span of white pixels above the character.
static int tag_width(SDL_Renderer *r,int center)
{
    SDL_Rect region={center-160,0,320,70};
    SDL_Surface *frame=SDL_RenderReadPixels(r,&region);
    if(!frame) return 0;
    int first=region.w,last=-1;
    for(int y=0;y<region.h;y++) for(int x=0;x<region.w;x++) {
        Uint8 red,green,blue,alpha;
        if(SDL_ReadSurfacePixel(frame,x,y,&red,&green,&blue,&alpha) &&
           red==255 && green==255 && blue==255) {
            first=SDL_min(first,x);
            last=SDL_max(last,x);
        }
    }
    SDL_DestroySurface(frame);
    return last-first+1;
}

int main(void)
{
    CHECK(SDL_Init(SDL_INIT_VIDEO) && TTF_Init());
    SDL_Window *w=NULL;
    SDL_Renderer *r=NULL;
    CHECK(SDL_CreateWindowAndRenderer("Skin tests",800,480,SDL_WINDOW_HIDDEN,&w,&r));
    CHECK(!check_clearing(r));
    SDL_Surface *base=SDL_CreateSurface(64,32,SDL_PIXELFORMAT_RGBA32);
    CHECK(base);
    SDL_FillSurfaceRect(base,NULL,SDL_MapSurfaceRGB(base,0,255,0));
    skin=SDL_CreateTextureFromSurface(r,base);
    SDL_DestroySurface(base);
    CHECK(skin);
    // The verified Java name must work even without a downloaded skin.
    Account missing={.name="Java_User42"};
    apply_profile(r,&missing);
    CHECK(!profile_skin && !SDL_strcmp(java_name,"Java_User42"));
    stop_account();
    CHECK(!java_name[0]);
    for(int height=32;height<=64;height+=32) {
        SDL_Surface *source=SDL_CreateSurface(64,height,SDL_PIXELFORMAT_RGBA32);
        CHECK(source);
        SDL_FillSurfaceRect(source,NULL,SDL_MapSurfaceRGB(source,255,0,0));
        SDL_IOStream *stream=SDL_IOFromDynamicMem();
        CHECK(stream && IMG_SavePNG_IO(source,stream,false));
        SDL_DestroySurface(source);
        Account a={.name="Pixel_Ranger2026",.slim=true};
        a.skin_size=SDL_GetIOSize(stream);
        a.skin_png=SDL_GetPointerProperty(SDL_GetIOProperties(stream),SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER,NULL);
        CHECK(a.skin_png);
        apply_profile(r,&a);
        wardrobe_profile_changed();
        SDL_CloseIO(stream);
        CHECK(profile_skin && slim_arms==(height==64));
        account=true;
        for(int signed_in=1;signed_in>=0;signed_in--) {
            for(int tab=WARDROBE;tab<=HOME;tab++) {
                select_page(tab);
                SDL_SetRenderDrawColor(r,0,0,0,255);
                SDL_RenderClear(r);
                draw_page(r,800,480,0);
                int span=tag_width(r,tab==HOME?400:196);
                CHECK(signed_in ? span>200 : span==81);
                SDL_Rect rect={tab==HOME?400:196,220,1,1};
                SDL_Surface *pixel=SDL_RenderReadPixels(r,&rect);
                Uint8 red,green,blue,alpha;
                CHECK(pixel && SDL_ReadSurfacePixel(pixel,0,0,&red,&green,&blue,&alpha));
                CHECK(signed_in ? red>green : green>red);
                SDL_DestroySurface(pixel);
            }
            if(signed_in) login(w);
            CHECK(!profile_skin && !slim_arms);
        }
    }
    destroy_clearing();
    destroy_nametags();
    wardrobe_destroy();
    SDL_DestroyTexture(skin);
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(w);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
