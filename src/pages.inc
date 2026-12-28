#include "topbar.h"
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_image/SDL_image.h>

#include "auth.h"
#include "settings.h"
#include "clearing.h"
#include "nametag.h"
#include "play.h"
#include "wardrobe.h"
#include "skins.h"
static Account session;
static SDL_Thread *worker;
static bool account;
// Only the UI thread updates this copy, even while the worker refreshes the session.
static char java_name[sizeof session.name];
static char status[96]="Microsoft login";

static SDL_Texture *skin,*shop_title;
static bool changed;

static SDL_Texture *profile_skin;
static bool slim_arms;
static SDL_Texture *caption(SDL_Renderer *r,const char *label,int size);

static void reset_skin(void)
{
    SDL_DestroyTexture(profile_skin);
    profile_skin=NULL;
    slim_arms=false;
}

static void apply_profile(SDL_Renderer *r,const Account *a)
{
    reset_skin();
    SDL_strlcpy(java_name,a->name,sizeof java_name);
    SDL_Surface *image=skin_decode(a->skin_png,a->skin_size);
    if(!image) return;
    profile_skin=SDL_CreateTextureFromSurface(r,image);
    SDL_DestroySurface(image);
    if(!profile_skin) return;
    SDL_SetTextureScaleMode(profile_skin,SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(profile_skin,SDL_BLENDMODE_BLEND);
    slim_arms=profile_skin->h==64 && a->slim;
}
static void stop_account(void)
{
    if(worker) {
        SDL_SetAtomicInt(&session.cancel,1);
        SDL_WaitThread(worker,NULL);
        worker=NULL;
    }
    reset_skin();
    wardrobe_profile_changed();
    auth_clear(&session);
    java_name[0]=0;
    account=false;
    SDL_strlcpy(status,"Microsoft login",sizeof status);
    changed=true;
}

static void start_account(SDL_Window *w)
{
    SDL_SetAtomicInt(&session.done,0);
    SDL_strlcpy(status,session.refresh?"Refreshing...   Cancel":"Signing in...   Cancel",sizeof status);
    worker=SDL_CreateThread(authenticate,"Microsoft login",&session);
    if(!worker) {
        stop_account();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Microsoft login","Could not start sign-in.",w);
        return;
    }
    account=changed=true;
}

static void login(SDL_Window *w)
{
    if(worker) {
        SDL_SetAtomicInt(&session.cancel,1);
        SDL_strlcpy(status,"Canceling...",sizeof status);
        changed=true;
    } else if(account) stop_account();
    else start_account(w);
}

static void update_account(SDL_Window *w)
{
    if(!worker) {
        if(account && !wardrobe_uploading() && SDL_GetTicks()>=session.renew) start_account(w);
        return;
    }
    if(!SDL_GetAtomicInt(&session.done)) return;
    SDL_WaitThread(worker,NULL);
    worker=NULL;
    if(SDL_GetAtomicInt(&session.cancel)) stop_account();
    else if(session.error) {
        const char *message=session.error;
        stop_account();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Microsoft login",message,w);
    } else {
        apply_profile(SDL_GetRenderer(w),&session);
        wardrobe_profile_changed();
        SDL_snprintf(status,sizeof status,"%s    Sign out",session.name);
        changed=true;
    }
}
static SDL_Texture *caption(SDL_Renderer *r,const char *label,int size)
{
    char *path=NULL;
    if(SDL_asprintf(&path,"%sassets/Inter-%s.ttf",SDL_GetBasePath(),size==28?"Medium":size==29?"Bold":"SemiBold")<0) return NULL;
    TTF_Font *f=TTF_OpenFont(path,size);
    SDL_free(path);
    if(!f) return NULL;
    SDL_Surface *surface=TTF_RenderText_Blended(f,label,0,(SDL_Color){232,232,236,255});
    TTF_CloseFont(f);
    if(!surface) return NULL;
    SDL_Texture *t=SDL_CreateTextureFromSurface(r,surface);
    SDL_DestroySurface(surface);
    return t;
}

static int page=HOME;
int current_page(void) { return page; }

void draw_page(SDL_Renderer *r,int w,int h,float time)
{
    int model_height=(int)(h*.93f);
    if(page!=SHOP) {
        SkinPreview active=wardrobe_model(r,skin,profile_skin,slim_arms,*java_name!=0,page==WARDROBE);
        float center=w*(page==HOME?.5f:.245f);
        float foot=model_height*.5f+16*model_scale(w,model_height);
        draw_clearing(r,(SDL_FRect){0,0,w,h},center,foot,prefs.accent,time);
        if(page==HOME) draw_home_details(r,w,h,foot,prefs.accent,time);
        else draw_fireflies(r,center*2,foot,SDL_min(h/160.f,w/310.f),prefs.accent,time,8);
        float head=draw_model(r,active.texture,active.slim,active.layers,center,w,model_height,time,true);
        draw_nametag(r,java_name,selected_version(),center,head,w*(page==HOME?.9f:.46f),model_height);
        if(page==WARDROBE) draw_wardrobe(r,w,h,center,worker!=NULL);
        return;
    }
    float scale=SDL_min(w/1000.f,h/544.f);
    SDL_FRect panel={14*scale,14*scale,w-28*scale,h-28*scale};
    SDL_SetRenderDrawColor(r,20,20,22,165);
    SDL_RenderFillRect(r,&panel);
    SDL_SetRenderDrawColor(r,52,52,56,255);
    SDL_RenderRect(r,&panel);
    SDL_Texture *t=shop_title;
    float tw=t->w*.5f*scale,th=t->h*.5f*scale;
    SDL_FRect d={panel.x+(panel.w-tw)/2,(h-th)/2,tw,th};
    SDL_RenderTexture(r,t,NULL,&d);
}

void select_page(int target) {
    if(target<WARDROBE || target>SHOP) return;
    if(page==WARDROBE && target!=WARDROBE) wardrobe_leave();
    page=target;
}
