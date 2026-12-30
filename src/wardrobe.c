#include "wardrobe.h"
#include "model.h"
#include "settings.h"
#include "skins.h"
#include <SDL3_ttf/SDL_ttf.h>

enum { SKINS, CAPES, HEAD, BACK, WAIST, SHOES, NAMETAGS, CATEGORIES };
static const char *sections[]={"Skins","Capes","Head","Back","Waist","Shoes","Nametags"};
enum { SEARCH=1, CLEAR, STARRED, IMPORT, CLASSIC, SLIM, REMOVE, EQUIP, YES, NO,
       PREV, NEXT, SAVE_COPY, CATEGORY=20, TILE=100 };
enum { NONE, DELETE_SKIN, PUBLISH };
static SkinLibrary lib;
static int category,chosen,wearing,transient=-1,dialog,pressed;
static bool signed_in,selected_slim,worn_slim,stars,searching;
static char query[96],message[160];
static int *results,total,first_row,rows;
static Uint32 file_event;
static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *base,*online;
static Account upload;
static SDL_Thread *uploader;
static Uint64 until;
static struct { int action; SDL_FRect bounds; } hits[100];
static int hit_count;
static void release_ui(void);

static void tell(const char *text)
{
    SDL_strlcpy(message,text,sizeof message);
    until=SDL_GetTicks()+5000;
}

#include "wardrobe_capes.inc"

static void focus_search(bool enable)
{
    if(enable==searching) return;
    if(enable) SDL_StartTextInput(window);
    else SDL_StopTextInput(window);
    searching=enable;
}

static void filter(void)
{
    first_row=total=0;
    int *list=SDL_realloc(results,lib.count*sizeof *results);
    if(!list) { tell("Not enough memory to list skins."); return; }
    results=list;
    // Show the current profile first, followed by imports from newest to oldest.
    for(int k=0;k<lib.count;k++) {
        int i=k<2?1-k:lib.count-k+1;
        SkinItem *item=&lib.items[i];
        if((i==SKIN_PROFILE && !online) || (stars && !item->star)) continue;
        if(!query[0] || SDL_strcasestr(item->name,query)) results[total++]=i;
    }
}

static void reveal(void)
{
    for(int k=0;k<total;k++) if(results[k]==chosen) {
        if(k/3<first_row) first_row=k/3;
        if(k/3>=first_row+rows) first_row=SDL_max(0,k/3-rows+1);
        break;
    }
}

static void select_skin(int i)
{
    chosen=i;
    selected_slim=i==wearing?worn_slim:lib.items[i].slim;
    dialog=NONE;
    until=0;
}

// Only visible rows, the selection and Home need texture slots. Keys are stable
// file IDs rather than array positions, so scrolling never invalidates selection.
typedef struct { int id; Uint64 tick; SDL_Texture *texture; } CachedSkin;
static CachedSkin cache[18];
static Uint64 tick;
static void clear_textures(int keep)
{
    for(int i=0;i<SDL_arraysize(cache);i++) if(cache[i].id!=keep) {
        SDL_DestroyTexture(cache[i].texture);
        SDL_zero(cache[i]);
    }
}

static SDL_Texture *texture(int index)
{
    if(index==SKIN_DEFAULT) return base;
    if(index==SKIN_PROFILE) return online;
    int id=lib.items[index].id;
    CachedSkin *slot=cache;
    for(int i=0;i<SDL_arraysize(cache);i++) {
        if(cache[i].id==id) { cache[i].tick=++tick; return cache[i].texture; }
        if(cache[i].tick<slot->tick) slot=&cache[i];
    }
    SDL_DestroyTexture(slot->texture);
    SDL_Surface *s=skin_pixels(id);
    *slot=(CachedSkin){id,++tick,s?SDL_CreateTextureFromSurface(renderer,s):NULL};
    SDL_DestroySurface(s);
    if(slot->texture) {
        SDL_SetTextureBlendMode(slot->texture,SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(slot->texture,SDL_SCALEMODE_NEAREST);
    }
    return slot->texture;
}

static bool reset_selection=true;
void wardrobe_profile_changed(void)
{
    model_clear_turn();
    clear_capes();
    reset_selection=true;
    transient=-1;
    dialog=NONE;
    online=NULL;
}

SkinPreview wardrobe_model(SDL_Renderer *r,SDL_Texture *fallback,SDL_Texture *profile,
                           bool slim,bool connected,bool preview)
{
    renderer=r;
    window=SDL_GetRenderWindow(r);
    base=fallback;
    online=profile;
    signed_in=connected;
    if(!lib.count && !skins_open(&lib) && !lib.count) return (SkinPreview){fallback,false,false};
    if(reset_selection) {
        lib.items[SKIN_PROFILE].slim=slim;
        lib.items[SKIN_PROFILE].legacy=profile && profile->h==32;
        wearing=connected?(transient>=0?transient:SKIN_PROFILE):lib.local;
        worn_slim=connected?slim:lib.local_slim;
        chosen=wearing;
        selected_slim=worn_slim;
        dialog=NONE;
        reset_selection=false;
        filter();
        reveal();
    }
    int index=preview && category==SKINS?chosen:wearing;
    SDL_Texture *t=texture(index);
    if(!t) return (SkinPreview){fallback,false,false};
    return (SkinPreview){t,preview && category==SKINS?selected_slim:worn_slim,index!=SKIN_DEFAULT};
}

static void imported(const char *error)
{
    if(error) { tell(error); return; }
    focus_search(false);
    query[0]=0;
    stars=false;
    category=SKINS;
    select_skin(lib.count-1);
    filter();
    reveal();
    tell("Added to your skin library.");
}

static void SDLCALL chosen_file(void *data,const char *const *files,int filter_index)
{
    (void)data;(void)filter_index;
    if(files && !files[0]) return;
    SDL_Event event={.type=file_event};
    event.user.data1=files?SDL_strdup(files[0]):NULL;
    if(!SDL_PushEvent(&event)) SDL_free(event.user.data1);
}

static void browse(void)
{
    static const SDL_DialogFileFilter png={"Minecraft skin","png"};
    if(!file_event) file_event=SDL_RegisterEvents(1);
    if(file_event) SDL_ShowOpenFileDialog(chosen_file,NULL,window,&png,1,NULL,false);
    else tell("Could not open the file picker. Drop a PNG here.");
}

bool wardrobe_uploading(void) { return uploader!=NULL; }

static void publish(Account *session)
{
    if(!session->token || SDL_GetTicks()>=session->expires) {
        tell("Sign in again before changing your public skin.");
        return;
    }
    SDL_Surface *s=chosen==SKIN_PROFILE?skin_decode(session->skin_png,session->skin_size):
        skin_pixels(lib.items[chosen].id);
    upload.skin_png=skin_encode(s,&upload.skin_size);
    SDL_DestroySurface(s);
    SDL_strlcpy(upload.id,session->id,sizeof upload.id);
    upload.token=SDL_strdup(session->token);
    upload.expires=session->expires;
    upload.slim=selected_slim;
    if(upload.skin_png && upload.token) uploader=SDL_CreateThread(upload_skin,"Minecraft skin",&upload);
    if(!uploader) {
        auth_clear(&upload);
        tell("Could not prepare the skin upload.");
    }
}

bool wardrobe_poll(Account *session)
{
    if(!uploader || !SDL_GetAtomicInt(&upload.done)) return false;
    SDL_WaitThread(uploader,NULL);
    uploader=NULL;
    if(changing_cape) {
        finish_cape(session);
        return false;
    }
    bool ok=!upload.error && !SDL_strcmp(session->id,upload.id);
    if(ok) {
        SDL_free(session->skin_png);
        session->skin_png=upload.skin_png;
        upload.skin_png=NULL;
        session->skin_size=upload.skin_size;
        session->slim=upload.slim;
        transient=chosen;
        reset_selection=true;
    }
    tell(ok?"Skin updated. Restart Minecraft to see it in game.":
        upload.error?upload.error:"Account changed. Refresh your Minecraft profile.");
    auth_clear(&upload);
    return ok;
}

static bool equipped(void) { return chosen==wearing && selected_slim==worn_slim; }
static bool removable(void) {
    return chosen>=SKIN_IMPORTED && chosen!=wearing && chosen!=lib.local;
}

static void equip(bool busy)
{
    if(equipped() || busy || !texture(chosen)) return;
    if(signed_in) { dialog=PUBLISH; return; }
    int previous=lib.local;
    bool slim=lib.local_slim;
    lib.local=chosen;
    lib.local_slim=selected_slim;
    if(!skins_save(&lib)) {
        lib.local=previous; lib.local_slim=slim;
        tell("Could not save your Home skin.");
        return;
    }
    wearing=chosen;
    worn_slim=selected_slim;
    tell("Equipped on Home.");
}

static void activate(int id,Account *session,bool busy)
{
    focus_search(id==SEARCH || id==CLEAR);
    if(dialog!=NONE) {
        int pending=dialog;
        dialog=NONE;
        if(id!=YES || busy) return;
        if(pending==PUBLISH && signed_in) publish(session);
        if(pending==DELETE_SKIN && removable()) {
            if(!skins_remove(&lib,chosen)) { tell("Could not remove the skin."); return; }
            if(wearing>chosen) wearing--;
            if(transient>chosen) transient--;
            clear_textures(-1);
            select_skin(wearing);
            filter();
            reveal();
            tell("Removed from the library.");
        }
    } else if(id>=CAPE_TILE) {
        select_cape(id-CAPE_TILE);
    } else if(id>=TILE) {
        int index=(id-TILE)/2;
        if(index>=lib.count) return;
        if((id-TILE)%2) {
            SkinItem *item=&lib.items[index];
            item->star=!item->star;
            if(!skins_save(&lib)) {
                item->star=!item->star;
                tell("Could not save favorites.");
            }
            if(stars) filter();
        } else select_skin(index);
    } else if(id>=CATEGORY) {
        category=id-CATEGORY;
        if(category==CAPES) select_cape(capes.active);
        else if(category==SKINS) model_turn_to(false);
        until=0;
    } else if(id==CAPE_EQUIP) publish_cape(session,busy);
    else if(id==CAPE_PREV) capes.first=SDL_max(0,capes.first-1);
    else if(id==CAPE_NEXT) capes.first=SDL_min(capes.first+1,SDL_max(0,capes.count/3-capes.rows+1));
    else if(id==IMPORT) browse();
    else if(id==SAVE_COPY && chosen==SKIN_PROFILE && !busy) {
        SDL_Surface *s=skin_decode(session->skin_png,session->skin_size);
        imported(skins_copy(&lib,s,session->name,selected_slim));
        SDL_DestroySurface(s);
    }
    else if(id==CLEAR) { query[0]=0; filter(); }
    else if(id==STARRED) { stars=!stars; filter(); }
    else if(id==PREV) first_row=SDL_max(0,first_row-1);
    else if(id==NEXT) first_row=SDL_max(0,SDL_min((total+2)/3-rows,first_row+1));
    else if(id==REMOVE && removable()) dialog=DELETE_SKIN;
    else if(id==EQUIP) equip(busy);
    else if((id==SLIM || id==CLASSIC) && !lib.items[chosen].legacy) {
        selected_slim=id==SLIM;
        if(chosen>=SKIN_IMPORTED) {
            bool old=lib.items[chosen].slim;
            lib.items[chosen].slim=selected_slim;
            if(!skins_save(&lib)) {
                lib.items[chosen].slim=old;
                tell("Could not remember the arm model.");
            }
        }
    }
}

static int hit(float x,float y)
{
    SDL_FPoint p={x,y};
    for(int i=hit_count-1;i>=0;i--)
        if(SDL_PointInRectFloat(&p,&hits[i].bounds)) return hits[i].action;
    return 0;
}

static void append_query(const char *text)
{
    if(!text) return;
    size_t n=SDL_strlen(query);
    SDL_utf8strlcpy(query+n,text,sizeof query-n);
    filter();
}

bool wardrobe_event(SDL_Window *w,const SDL_Event *e,bool active,Account *session,bool busy)
{
    if(file_event && e->type==file_event) {
        if(active && category==SKINS && !uploader && !dialog) {
            if(e->user.data1) imported(skins_import(&lib,e->user.data1));
            else tell("Could not open the file picker.");
        }
        SDL_free(e->user.data1);
        return true;
    }
    if(!active || !lib.count || reset_selection) return false;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) { pressed=0; focus_search(false); }
    if(uploader) return false;
    if(e->type==SDL_EVENT_DROP_FILE && category==SKINS && !dialog && e->drop.data) {
        imported(skins_import(&lib,e->drop.data));
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        if(e->button.button!=SDL_BUTTON_LEFT) return false;
        int target=hit(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if(!target) focus_search(false);
            pressed=target;
            return target || dialog;
        }
        int start=pressed;
        pressed=0;
        if(start && start==target) activate(target,session,busy);
        else if(!start && dialog) dialog=NONE;
        return start!=0;
    }
    if(e->type==SDL_EVENT_MOUSE_WHEEL && category==CAPES && capes.count) {
        activate(e->wheel.y>0?CAPE_PREV:CAPE_NEXT,session,busy);
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_WHEEL && !category && !dialog) {
        activate(e->wheel.y>0?PREV:NEXT,session,busy);
        return true;
    }
    if(e->type==SDL_EVENT_TEXT_INPUT && searching) {
        append_query(e->text.text);
        return true;
    }
    if(e->type!=SDL_EVENT_KEY_DOWN) return false;
    SDL_Keycode key=e->key.key;
    bool ctrl=(e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))!=0;
    if(dialog) {
        if(key==SDLK_ESCAPE) dialog=NONE;
        else if(key==SDLK_RETURN && !e->key.repeat) activate(YES,session,busy);
        return true;
    }
    if(key==SDLK_TAB) {
        int step=(e->key.mod&SDL_KMOD_SHIFT)?CATEGORIES-1:1;
        activate(CATEGORY+(category+step)%CATEGORIES,session,busy);
        return true;
    }
    if(category==CAPES && capes.count) {
        if(key==SDLK_RETURN && !e->key.repeat) publish_cape(session,busy);
        else if(key==SDLK_UP || key==SDLK_DOWN)
            select_cape(SDL_clamp(capes.selected+(key==SDLK_UP?-1:1),0,capes.count));
        else return false;
        return true;
    }
    if(category) return false;
    if(ctrl && key==SDLK_F) { window=w; focus_search(true); return true; }
    if(searching) {
        if(key==SDLK_ESCAPE) { query[0]=0; filter(); focus_search(false); }
        if(key==SDLK_RETURN) { if(total) select_skin(results[0]); focus_search(false); }
        if(key==SDLK_BACKSPACE && *query) {
            size_t n=SDL_strlen(query);
            do { --n; } while(n && (query[n]&0xc0)==0x80);
            query[n]=0;
            filter();
        }
        if(ctrl && key==SDLK_V && !e->key.repeat) {
            char *text=SDL_GetClipboardText();
            append_query(text);
            SDL_free(text);
        }
        return true;
    }
    if(ctrl && key==SDLK_O && !e->key.repeat) { browse(); return true; }
    if(key==SDLK_RETURN && !e->key.repeat) { equip(busy); return true; }
    if(key==SDLK_DELETE && removable()) { dialog=DELETE_SKIN; return true; }
    if(total && (key==SDLK_DOWN || key==SDLK_UP)) {
        int i=0;
        while(i<total && results[i]!=chosen) i++;
        select_skin(results[(i==total?0:(i+(key==SDLK_DOWN?1:total-1))%total)]);
        reveal();
        return true;
    }
    return false;
}

void wardrobe_leave(void)
{
    model_clear_turn();
    focus_search(false);
    pressed=hit_count=dialog=category=0;
    stars=false; query[0]=0;
    if(lib.count && !uploader) {
        select_skin(wearing);
        filter();
        reveal();
    }
    clear_textures(lib.count?lib.items[lib.local].id:-1);
    release_ui();
}

void wardrobe_destroy(void)
{
    if(uploader) {
        SDL_SetAtomicInt(&upload.cancel,1);
        SDL_WaitThread(uploader,NULL);
        uploader=NULL;
        changing_cape=false;
        auth_clear(&upload);
    }
    wardrobe_leave();
    clear_textures(-1);
    SDL_free(results);
    results=NULL;
    SDL_free(lib.items);
    SDL_zero(lib);
    wardrobe_profile_changed();
    if(cape_thread) {
        SDL_WaitThread(cape_thread,NULL);
        cape_thread=NULL;
        auth_clear(&cape_download);
    }
    renderer=NULL;
}

#include "wardrobe_view.inc"
