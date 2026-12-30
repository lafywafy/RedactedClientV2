#include <SDL3_image/SDL_image.h>

enum { CAPE_TILE=1000000, CAPE_EQUIP=14, CAPE_PREV, CAPE_NEXT };
static struct {
    Cape *items;
    SDL_Texture **textures;
    int count,selected,active,first,rows;
    bool loaded;
} capes;
static bool changing_cape;
static Account cape_download;
static char download_hash[65];
static SDL_Thread *cape_thread;

static void clear_capes(void)
{
    if(cape_thread) SDL_SetAtomicInt(&cape_download.cancel,1);
    for(int i=0;i<capes.count;i++) SDL_DestroyTexture(capes.textures[i]);
    SDL_free(capes.textures);
    SDL_free(capes.items);
    SDL_zero(capes);
}

static int SDLCALL download_cape(void *data)
{
    Account *job=data;
    job->skin_png=cape_texture_data(job,download_hash,&job->skin_size);
    SDL_SetAtomicInt(&job->done,1);
    return 0;
}

static SDL_Texture *decode_cape(const void *png,size_t length)
{
    static const Uint8 signature[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
    const Uint8 *bytes=png;
    if(!png || length<24 || SDL_memcmp(bytes,signature,sizeof signature)) return NULL;
    Uint32 width,height;
    SDL_memcpy(&width,bytes+16,4);
    SDL_memcpy(&height,bytes+20,4);
    width=SDL_Swap32BE(width);
    height=SDL_Swap32BE(height);
    if(width<64 || width>1024 || width%64 || height!=width/2) return NULL;
    SDL_IOStream *stream=SDL_IOFromConstMem(png,length);
    if(!stream) return NULL;
    SDL_Surface *surface=IMG_LoadPNG_IO(stream);
    SDL_CloseIO(stream);
    if(!surface) return NULL;
    SDL_Texture *texture=SDL_CreateTextureFromSurface(renderer,surface);
    SDL_DestroySurface(surface);
    if(texture) {
        SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    }
    return texture;
}

static int downloading;
static int next_cape;
bool wardrobe_capes(const Account *session)
{
    if(cape_thread && SDL_GetAtomicInt(&cape_download.cancel)) {
        if(!SDL_GetAtomicInt(&cape_download.done)) return false;
        SDL_WaitThread(cape_thread,NULL);
        cape_thread=NULL;
        auth_clear(&cape_download);
    }
    if(!session || !session->token || !renderer) return false;
    bool changed=!capes.loaded;
    if(!capes.loaded) {
        capes.loaded=true;
        if(!session->cape_count) return true;
        capes.items=SDL_calloc(session->cape_count,sizeof *capes.items);
        capes.textures=SDL_calloc(session->cape_count,sizeof *capes.textures);
        if(!capes.items || !capes.textures) {
            clear_capes();
            return false;
        }
        capes.count=session->cape_count;
        SDL_memcpy(capes.items,session->capes,capes.count*sizeof *capes.items);
        for(int i=0;i<capes.count;i++) if(capes.items[i].active) capes.active=i+1;
        capes.selected=capes.active;
        if(category==CAPES && capes.selected) model_turn_to(true);
        next_cape=0;
    }

    if(cape_thread) {
        if(!SDL_GetAtomicInt(&cape_download.done)) return false;
        SDL_WaitThread(cape_thread,NULL);
        cape_thread=NULL;
        capes.textures[downloading]=decode_cape(cape_download.skin_png,cape_download.skin_size);
        auth_clear(&cape_download);
        changed=true;
    }
    while(next_cape<capes.count) {
        downloading=next_cape++;
        if(!*capes.items[downloading].hash) continue;
        SDL_strlcpy(download_hash,capes.items[downloading].hash,sizeof download_hash);
        cape_thread=SDL_CreateThread(download_cape,"Cape texture",&cape_download);
        if(cape_thread) break;
    }
    return changed;
}

SDL_Texture *wardrobe_cape(bool preview)
{
    int index=preview && category==CAPES?capes.selected:capes.active;
    return index?capes.textures[index-1]:NULL;
}

static void select_cape(int index)
{
    if(index<0 || index>capes.count) return;
    capes.selected=index;
    model_turn_to(index>0);
    capes.first=SDL_clamp(capes.first,index/3-SDL_max(1,capes.rows)+1,index/3);
    until=0;
}

static void publish_cape(Account *session,bool busy)
{
    if(busy || !signed_in || !capes.count || capes.selected==capes.active || uploader) return;
    if(!session->token || SDL_GetTicks()>=session->expires) {
        tell("Session expired. Sign in again.");
        return;
    }
    SDL_strlcpy(upload.id,session->id,sizeof upload.id);
    upload.token=SDL_strdup(session->token);
    upload.expires=session->expires;
    if(capes.selected) SDL_strlcpy(upload.cape_id,capes.items[capes.selected-1].id,sizeof upload.cape_id);
    if(upload.token) uploader=SDL_CreateThread(equip_cape,"Minecraft cape",&upload);
    changing_cape=uploader!=NULL;
    if(!uploader) {
        auth_clear(&upload);
        tell("Could not start the cape update.");
    }
}

static void finish_cape(Account *session)
{
    bool ok=!upload.error && !SDL_strcmp(session->id,upload.id) && session->cape_count==capes.count;
    if(ok) {
        capes.active=0;
        for(int i=0;i<capes.count;i++) {
            bool active=!SDL_strcmp(capes.items[i].id,upload.cape_id);
            capes.items[i].active=active;
            session->capes[i].active=active;
            if(active) capes.active=i+1;
        }
        capes.selected=capes.active;
    }
    tell(ok?"Cape updated. Restart Minecraft to see it in game.":
        upload.error?upload.error:"Account changed. Refresh your Minecraft profile.");
    changing_cape=false;
    auth_clear(&upload);
}
