#include "topbar.h"
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_image/SDL_image.h>

#include "auth.h"
#include "settings.h"
#include "clearing.h"
#include "nametag.h"
#include "play.h"
static Account session;
static SDL_Thread *worker;
static bool account;
// Only the UI thread updates this copy, even while the worker refreshes the session.
static char java_name[sizeof session.name];
static char status[96]="Microsoft login";

static SDL_Texture *skin,*skin_name,*title[3];
static bool changed;

static SDL_Texture *profile_skin,*profile_name;
static bool slim_arms;
static SDL_Texture *caption(SDL_Renderer *r,const char *label,int size);

static void reset_skin(void)
{
    SDL_DestroyTexture(profile_skin);
    SDL_DestroyTexture(profile_name);
    profile_skin=profile_name=NULL;
    slim_arms=false;
}

static void apply_profile(SDL_Renderer *r,const Account *a)
{
    reset_skin();
    SDL_strlcpy(java_name,a->name,sizeof java_name);
    const unsigned char *p=(const unsigned char *)a->skin_png;
    static const unsigned char header[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,64,0,0,0};
    if(!p || a->skin_size<24 || SDL_memcmp(p,header,sizeof header) || (p[23]!=32 && p[23]!=64)) return;
    SDL_IOStream *stream=SDL_IOFromConstMem(p,a->skin_size);
    if(!stream) return;
    SDL_Surface *image=IMG_LoadPNG_IO(stream);
    SDL_CloseIO(stream);
    if(!image) return;
    if(image->w==64 && image->h==p[23]) profile_skin=SDL_CreateTextureFromSurface(r,image);
    SDL_DestroySurface(image);
    if(!profile_skin) return;
    SDL_SetTextureScaleMode(profile_skin,SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(profile_skin,SDL_BLENDMODE_BLEND);
    slim_arms=profile_skin->h==64 && a->slim;
    profile_name=caption(r,a->name,34);
    if(!profile_name) reset_skin();
}
static void stop_account(void)
{
    if(worker) {
        SDL_SetAtomicInt(&session.cancel,1);
        SDL_WaitThread(worker,NULL);
        worker=NULL;
    }
    reset_skin();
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
        if(account && SDL_GetTicks()>=session.renew) start_account(w);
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
    SDL_Texture *active=profile_skin?profile_skin:skin;
    // Leave room beneath the feet for the Home controls, including at minimum size.
    int model_height=page==HOME?(int)(h*.93f):h;
    if(page!=SHOP) {
        float center=w*(page==HOME?.5f:.26f);
        float foot=model_height*.5f+16*model_scale(w,model_height);
        draw_clearing(r,(SDL_FRect){0,0,w,h},center,foot,prefs.accent,time);
        float head=draw_model(r,active,slim_arms,profile_skin!=NULL,center,w,model_height,time);
        draw_nametag(r,java_name,selected_version(),center,head,w*(page==HOME?.9f:.48f),model_height);
    }
    if(page==HOME) return;
    float scale=SDL_min(w/1000.f,h/544.f);
    SDL_FRect panel={14*scale,14*scale,w-28*scale,h-28*scale};
    if(page==WARDROBE) { panel.x=w*.54f; panel.w=w-panel.x-14*scale; }
    SDL_SetRenderDrawColor(r,20,20,22,165);
    SDL_RenderFillRect(r,&panel);
    SDL_SetRenderDrawColor(r,52,52,56,255);
    SDL_RenderRect(r,&panel);
    SDL_Texture *t=title[page];
    float tw=t->w*.5f*scale,th=t->h*.5f*scale;
    SDL_FRect d={panel.x+(panel.w-tw)/2,(h-th)/2,tw,th};
    if(page==WARDROBE) {
        d.y=panel.y+30*scale;
        SDL_RenderTexture(r,t,NULL,&d);
        SDL_FRect row={panel.x+24*scale,panel.y+90*scale,panel.w-48*scale,88*scale};
        SDL_SetRenderDrawColor(r,41,37,41,235);
        SDL_RenderFillRect(r,&row);
        Uint32 stripe_color=tint(0xff353d,prefs.accent);
        SDL_SetRenderDrawColor(r,stripe_color>>16,stripe_color>>8,stripe_color,255);
        SDL_RenderRect(r,&row);
        SDL_FRect stripe={row.x,row.y,4*scale,row.h};
        SDL_RenderFillRect(r,&stripe);
        SDL_FRect face={row.x+20*scale,row.y+16*scale,56*scale,56*scale};
        SDL_FRect src={8,8,8,8};
        SDL_RenderTexture(r,active,&src,&face);
        if(profile_skin) {
            src.x=40;
            SDL_RenderTexture(r,active,&src,&face);
        }
        t=profile_name?profile_name:skin_name;
        d=(SDL_FRect){row.x+100*scale,row.y+(row.h-t->h*.5f*scale)/2,t->w*.5f*scale,t->h*.5f*scale};
    }
    SDL_RenderTexture(r,t,NULL,&d);
}

void select_page(int target) { if(target>=WARDROBE && target<=SHOP) page=target; }
