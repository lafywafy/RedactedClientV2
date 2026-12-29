#include "topbar.h"
#include <string.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_image/SDL_image.h>

#include "auth.h"
#include "credentials.h"
#include "settings.h"
#include "clearing.h"
#include "nametag.h"
#include "play.h"
#include "wardrobe.h"
#include "skins.h"
static Account session;
enum { MAX_ACCOUNTS=10 };
// Retain access to existing saves from versions that allowed 21 profiles.
static Account parked[21],retry_login;
static int parked_count;
static SDL_Thread *worker;
static bool account;
static bool account_limit(void) { return parked_count+account>=MAX_ACCOUNTS; }
static Account head_job;
static SDL_Thread *head_worker;
static char head_queue[SDL_arraysize(parked)][33];
static int head_count;
// Only the UI thread updates this copy, even while the worker refreshes the session.
static char java_name[sizeof session.name];
static char status[96]="Microsoft login";

static SDL_Texture *skin,*shop_title;
static bool changed;

static SDL_Texture *profile_skin,*cached_head;
static bool slim_arms;
static SDL_Texture *caption(SDL_Renderer *r,const char *label,int size);

static void reset_skin(void)
{
    SDL_DestroyTexture(profile_skin);
    SDL_DestroyTexture(cached_head);
    cached_head=NULL;
    profile_skin=NULL;
    slim_arms=false;
}

// Two 8x8 RGBA layers, side by side. Keep these separate from full model skins.
typedef Uint8 HeadPixels[8][64];
static bool head_path(char *path,const char *id)
{
    if(!*data_root || SDL_strlen(id)!=32 || strspn(id,"0123456789abcdefABCDEF")!=32) return false;
    SDL_snprintf(path,1100,"%shead-%s.rgba",data_root,id);
    return true;
}

static void save_head(const Account *a,SDL_Surface *image)
{
    char path[1100],tmp[1110];
    if(a->temporary || !head_path(path,a->id)) return;
    HeadPixels pixels;
    for(int y=0;y<8;y++) {
        Uint8 *row=(Uint8 *)image->pixels+(y+8)*image->pitch;
        SDL_memcpy(pixels[y],row+8*4,32);
        SDL_memcpy(pixels[y]+32,row+40*4,32);
    }
    SDL_snprintf(tmp,sizeof tmp,"%s.tmp",path);
    if(!SDL_SaveFile(tmp,pixels,sizeof pixels) || !SDL_RenamePath(tmp,path)) SDL_RemovePath(tmp);
}

static SDL_Surface *load_head(const char *id)
{
    char path[1100];
    if(!head_path(path,id)) return NULL;
    SDL_IOStream *file=SDL_IOFromFile(path,"rb");
    if(!file) return NULL;
    HeadPixels pixels;
    bool ok=SDL_GetIOSize(file)==sizeof pixels && SDL_ReadIO(file,pixels,sizeof pixels)==sizeof pixels;
    SDL_CloseIO(file);
    if(!ok) return NULL;
    SDL_Surface *s=SDL_CreateSurface(16,8,SDL_PIXELFORMAT_RGBA32);
    if(s) for(int y=0;y<8;y++) SDL_memcpy((Uint8 *)s->pixels+y*s->pitch,pixels[y],64);
    return s;
}

static bool forget_profile(const char *id)
{
    if(!forget_account(id)) return false;
    char path[1100];
    if(head_path(path,id)) SDL_RemovePath(path);
    return true;
}

static SDL_Texture *profile_texture(SDL_Renderer *r,SDL_Surface *image)
{
    if(!image) return NULL;
    SDL_Texture *texture=SDL_CreateTextureFromSurface(r,image);
    SDL_DestroySurface(image);
    if(texture) {
        SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    }
    return texture;
}
static void apply_profile(SDL_Renderer *r,const Account *a)
{
    reset_skin();
    SDL_strlcpy(java_name,a->name,sizeof java_name);
    SDL_Surface *image=skin_decode(a->skin_png,a->skin_size);
    if(image) save_head(a,image);
    else cached_head=profile_texture(r,load_head(a->id));
    profile_skin=profile_texture(r,image);
    slim_arms=profile_skin && profile_skin->h==64 && a->slim;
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

enum { SIGN_IN_CANCEL, SIGN_IN_BROWSER, SIGN_IN_DEVICE };
static int choose_sign_in(SDL_Window *w)
{
    const SDL_MessageBoxButtonData buttons[]={
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,SIGN_IN_CANCEL,"Cancel"},
        {0,SIGN_IN_BROWSER,"Browser"},
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,SIGN_IN_DEVICE,"Device code"}
    };
    const SDL_MessageBoxData dialog={SDL_MESSAGEBOX_INFORMATION,w,"Microsoft sign-in",
        "Choose Browser to sign in on this computer, or Device code to use a phone or another browser.",
        SDL_arraysize(buttons),buttons,NULL};
    int choice=0;
    if(!SDL_ShowMessageBox(&dialog,&choice)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Microsoft sign-in","Could not open sign-in options.",w);
        return SIGN_IN_CANCEL;
    }
    return choice==SIGN_IN_BROWSER || choice==SIGN_IN_DEVICE ? choice : SIGN_IN_CANCEL;
}

static void start_account(SDL_Window *w)
{
    if(!session.id[0] && parked_count>=MAX_ACCOUNTS) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Accounts","Select a saved account or sign one out first. The limit is 10 accounts.",w);
        return;
    }
    // Keep only display metadata available for retry after a network or keyring failure.
    SDL_zero(retry_login);
    if(!session.temporary && session.id[0]) {
        SDL_strlcpy(retry_login.id,session.id,sizeof retry_login.id);
        SDL_strlcpy(retry_login.name,session.name,sizeof retry_login.name);
    }
    SDL_SetAtomicInt(&session.done,0);
    SDL_SetAtomicInt(&session.finished,0);
    SDL_SetAtomicInt(&session.sign_in_approved,0);
    session.fresh_login=!session.id[0] && parked_count>0;
    SDL_SetAtomicInt(&session.cancel,0);
    const char *progress="Signing in...   Cancel";
    if(session.id[0]) progress="Refreshing...   Cancel";
    else if(session.browser_login) progress="Check browser   Cancel";
    SDL_strlcpy(status,progress,sizeof status);
    static LoginJob login_job;
    login_job=(LoginJob){&session,parked,parked_count};
    worker=SDL_CreateThread(persistent_login,"Microsoft login",&login_job);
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
    } else if(account) {
        if(session.id[0] && !forget_profile(session.id))
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Sign out","Could not remove saved credentials. Unlock the system keyring and try again.",w);
        else stop_account();
    }
    else {
        int method=choose_sign_in(w);
        if(method==SIGN_IN_CANCEL) return;
        session.browser_login=method==SIGN_IN_BROWSER;
        start_account(w);
    }
}

static void update_account(SDL_Window *w)
{
    if(!worker) {
        if(account && !wardrobe_uploading() && SDL_GetTicks()>=session.renew) start_account(w);
        return;
    }
    if(!SDL_GetAtomicInt(&session.finished)) {
        int wait=SDL_GetAtomicInt(&session.wait_seconds);
        bool verifying=SDL_GetAtomicInt(&session.sign_in_approved)!=0;
        if(!SDL_GetAtomicInt(&session.cancel) && (wait || verifying || !SDL_strncmp(status,"Retry in ",9))) {
            char next[96];
            if(wait) SDL_snprintf(next,sizeof next,"Retry in %ds    Cancel",wait);
            else SDL_strlcpy(next,verifying?"Verifying Minecraft...   Cancel":"Signing in...   Cancel",sizeof next);
            if(SDL_strcmp(status,next)) {
                SDL_strlcpy(status,next,sizeof status);
                changed=true;
            }
        }
        return;
    }
    SDL_WaitThread(worker,NULL);
    worker=NULL;
    SDL_zero(session.user_code);
    session.verification_uri=NULL;
    session.browser_login=false;
    if(SDL_GetAtomicInt(&session.cancel) || session.error) {
        char message[512]={0};
        if(!SDL_GetAtomicInt(&session.cancel) && session.error) {
            if(session.service && session.http_status)
                SDL_snprintf(message,sizeof message,"%s (HTTP %ld)\n%s",session.service,session.http_status,session.error);
            else SDL_snprintf(message,sizeof message,"%s\n%s",session.service?session.service:"Account sign-in",session.error);
        }
        if(retry_login.id[0] && parked_count<SDL_arraysize(parked))
            parked[parked_count++]=retry_login;
        stop_account();
        if(*message) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Account sign-in",message,w);
    } else {
        apply_profile(SDL_GetRenderer(w),&session);
        wardrobe_profile_changed();
        if(session.temporary) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING,"Microsoft login",
            "Signed in for this session. Could not save your login securely. Check your system keyring.",w);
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
        bool preview=page==WARDROBE;
        float head=draw_model_with_cape(r,active.texture,wardrobe_cape(preview),active.slim,
            active.layers,center,w,model_height,time,true,preview && wardrobe_cape_preview());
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
