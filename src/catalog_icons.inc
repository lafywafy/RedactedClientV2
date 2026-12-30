#ifdef USE_WEBP_DECODER
#include <webp/decode.h>
#endif
// Owned by the serial catalog worker. Only Modrinth images survive a search.
static struct { char url[512]; SDL_Surface *image; } thumbnails[64];
static unsigned next_thumbnail;
void free_catalog_icons(void) {
    for(size_t i=0;i<SDL_arraysize(thumbnails);i++) SDL_DestroySurface(thumbnails[i].image);
    SDL_zero(thumbnails);
}
static SDL_Surface *project_icon(Context *c,const Project *project) {
    const char *url=project->icon_url;
    bool forge=starts_with(url,"https://media.forgecdn.net/") || starts_with(url,"https://mediafilez.forgecdn.net/");
    bool modrinth=starts_with(url,"https://cdn.modrinth.com/") || starts_with(url,"https://cdn-raw.modrinth.com/");
    if(!(project->curse?forge:modrinth) || strpbrk(url,"\\\r\n")) return NULL;
    if(modrinth) {
        for(size_t i=0;i<SDL_arraysize(thumbnails);i++)
            if(!strcmp(url,thumbnails[i].url)) return SDL_DuplicateSurface(thumbnails[i].image);
    }
    Transfer t={.ctx=c,.limit=2*MB};
    SDL_Surface *source=NULL;
    if(request(c,url,&t)) {
#ifdef USE_WEBP_DECODER
        int w,h;
        const Uint8 *bytes=(const Uint8 *)t.data;
        if(WebPGetInfo(bytes,t.size,&w,&h)) {
            if(w<=2048 && h<=2048) source=SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32);
            if(source && !WebPDecodeRGBAInto(bytes,t.size,source->pixels,h*source->pitch,source->pitch)) {
                SDL_DestroySurface(source);
                source=NULL;
            }
        } else
#endif
        {
            SDL_IOStream *io=SDL_IOFromConstMem(t.data,t.size);
            if(io) {
                if(IMG_isPNG(io) || IMG_isJPG(io) || IMG_isWEBP(io) || IMG_isGIF(io))
                    source=IMG_Load_IO(io,true);
                else SDL_CloseIO(io);
            }
        }
    }
    // A missing thumbnail must not turn a valid search into an error.
    c->job->error[0]=0;
    SDL_free(t.data);
    if(!source) return NULL;
    SDL_Surface *image=SDL_ScaleSurface(source,96,96,SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(source);
    if(image && modrinth) {
        size_t slot=next_thumbnail++%SDL_arraysize(thumbnails);
        SDL_DestroySurface(thumbnails[slot].image);
        copy_to(thumbnails[slot].url,url);
        thumbnails[slot].image=image;
        return SDL_DuplicateSurface(image);
    }
    return image;
}
