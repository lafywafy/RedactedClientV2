#include "skins.h"
#include "settings.h"
#include "../vendor/cJSON.h"
#include <SDL3_image/SDL_image.h>

enum { MAX_PNG=1024*1024, MAX_LIBRARY=4*1024*1024 };

SDL_Surface *skin_decode(const void *png,size_t length)
{
    static const Uint8 header[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,64,0,0,0};
    const Uint8 *p=png;
    if(!p || length<24 || length>MAX_PNG || SDL_memcmp(header,p,sizeof header) ||
       (p[23]!=32 && p[23]!=64)) return NULL;
    SDL_IOStream *stream=SDL_IOFromConstMem(p,length);
    if(!stream) return NULL;
    SDL_Surface *raw=IMG_LoadPNG_IO(stream);
    SDL_CloseIO(stream);
    if(!raw) return NULL;
    SDL_Surface *s=raw->w==64 && raw->h==p[23]?SDL_ConvertSurface(raw,SDL_PIXELFORMAT_RGBA32):NULL;
    SDL_DestroySurface(raw);
    if(s) SDL_SetSurfaceBlendMode(s,SDL_BLENDMODE_BLEND);
    return s;
}

SDL_Surface *skin_default(void)
{
    char path[1200];
    SDL_snprintf(path,sizeof path,"%sassets/fallback.png",SDL_GetBasePath());
    SDL_Surface *image=IMG_Load(path);
    if(!image) return NULL;
    SDL_Surface *atlas=SDL_ScaleSurface(image,64,32,SDL_SCALEMODE_NEAREST);
    SDL_DestroySurface(image);
    if(!atlas) return NULL;
    SDL_Surface *s=SDL_ConvertSurface(atlas,SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(atlas);
    // The supplied enlarged classic skin has a white background in the hat area.
    if(s) SDL_FillSurfaceRect(s,&(SDL_Rect){32,0,32,16},0);
    return s;
}

// Generate only the pixels that were previewed. No source paths or PNG metadata
// travel with the upload. Mirror the legacy right limbs onto the modern left UVs.
char *skin_encode(SDL_Surface *source,size_t *length)
{
    *length=0;
    if(!source || source->w!=64 || (source->h!=32 && source->h!=64)) return NULL;
    SDL_Surface *s=SDL_CreateSurface(64,64,SDL_PIXELFORMAT_RGBA32);
    if(!s) return NULL;
    SDL_ClearSurface(s,0,0,0,0);
    SDL_SetSurfaceBlendMode(source,SDL_BLENDMODE_NONE);
    bool ok=SDL_BlitSurface(source,NULL,s,NULL);
    SDL_SetSurfaceBlendMode(source,SDL_BLENDMODE_BLEND);
    if(ok && source->h==32) {
        for(int limb=0;limb<2;limb++) for(int y=0;y<16;y++) {
            Uint32 *src=(Uint32 *)((Uint8 *)s->pixels+(y+16)*s->pitch)+40*limb;
            Uint32 *dst=(Uint32 *)((Uint8 *)s->pixels+(y+48)*s->pitch)+16+16*limb;
            for(int x=0;x<16;x++) {
                if(y<4 && (x<4 || x>=12)) continue;
                int side=x/4;
                if(y>=4 && (side==0 || side==2)) side=2-side;
                dst[x]=src[side*4+3-x%4];
            }
        }
    }
    SDL_IOStream *out=SDL_IOFromDynamicMem();
    char *bytes=NULL;
    if(ok && out && IMG_SavePNG_IO(s,out,false)) {
        Sint64 size=SDL_GetIOSize(out);
        if(size>0 && size<=MAX_PNG && SDL_SeekIO(out,0,SDL_IO_SEEK_SET)==0) {
            bytes=SDL_malloc((size_t)size);
            if(bytes && SDL_ReadIO(out,bytes,(size_t)size)==size) *length=(size_t)size;
            else { SDL_free(bytes); bytes=NULL; }
        }
    }
    if(out) SDL_CloseIO(out);
    SDL_DestroySurface(s);
    return bytes;
}

static void file_path(char path[1200],int id)
{
    SDL_snprintf(path,1200,"%swardrobe/%d.png",data_root,id);
}

static SDL_Surface *read_png(const char *path)
{
    SDL_PathInfo info;
    if(!SDL_GetPathInfo(path,&info) || info.type!=SDL_PATHTYPE_FILE || info.size>MAX_PNG) return NULL;
    size_t n=0;
    void *bytes=SDL_LoadFile(path,&n);
    SDL_Surface *s=skin_decode(bytes,n);
    SDL_free(bytes);
    return s;
}

SDL_Surface *skin_pixels(int id)
{
    if(!id) return skin_default();
    char path[1200];
    file_path(path,id);
    return read_png(path);
}

static bool reserve(SkinLibrary *lib)
{
    if(lib->count<lib->capacity) return true;
    int capacity=lib->capacity?lib->capacity*2:16;
    SkinItem *items=SDL_realloc(lib->items,capacity*sizeof *items);
    if(!items) return false;
    lib->items=items;
    lib->capacity=capacity;
    return true;
}

bool skins_open(SkinLibrary *lib)
{
    if(!reserve(lib)) return false;
    lib->items[SKIN_DEFAULT]=(SkinItem){.name="Default",.legacy=true};
    lib->items[SKIN_PROFILE]=(SkinItem){.name="Minecraft profile",.id=1};
    lib->count=SKIN_IMPORTED;
    char path[1200];
    SDL_snprintf(path,sizeof path,"%swardrobe/library.json",data_root);
    SDL_PathInfo info;
    if(!*data_root || !SDL_GetPathInfo(path,&info)) return true;
    char *raw=info.size<=MAX_LIBRARY?SDL_LoadFile(path,NULL):NULL;
    cJSON *root=raw?cJSON_Parse(raw):NULL;
    SDL_free(raw);
    cJSON *array=cJSON_GetObjectItem(root,"skins"),*entry;
    bool ok=cJSON_IsArray(array);
    int last=1;
    cJSON_ArrayForEach(entry,array) {
        cJSON *id=cJSON_GetObjectItem(entry,"id");
        const char *name=cJSON_GetStringValue(cJSON_GetObjectItem(entry,"name"));
        if(!cJSON_IsNumber(id) || id->valueint<=last || !name || !*name || !reserve(lib)) {
            ok=false;
            break;
        }
        last=id->valueint;
        SkinItem *item=&lib->items[lib->count++];
        *item=(SkinItem){.id=last,.star=cJSON_IsTrue(cJSON_GetObjectItem(entry,"star")),
            .slim=cJSON_IsTrue(cJSON_GetObjectItem(entry,"slim")),
            .legacy=cJSON_IsTrue(cJSON_GetObjectItem(entry,"legacy"))};
        SDL_utf8strlcpy(item->name,name,sizeof item->name);
        if(cJSON_GetNumberValue(cJSON_GetObjectItem(root,"local"))==last) lib->local=lib->count-1;
    }
    lib->local_slim=lib->local && cJSON_IsTrue(cJSON_GetObjectItem(root,"localSlim"));
    lib->items[0].star=cJSON_IsTrue(cJSON_GetObjectItem(root,"defaultStar"));
    lib->items[1].star=cJSON_IsTrue(cJSON_GetObjectItem(root,"profileStar"));
    cJSON_Delete(root);
    lib->readonly=!ok;
    return ok;
}

static bool folder(void)
{
    char dir[1200];
    SDL_snprintf(dir,sizeof dir,"%swardrobe",data_root);
    return *data_root && SDL_CreateDirectory(dir);
}

bool skins_save(const SkinLibrary *lib)
{
    if(lib->readonly || !folder()) return false;
    cJSON *root=cJSON_CreateObject();
    if(!root) return false;
    cJSON *array=cJSON_AddArrayToObject(root,"skins");
    bool ok=array && cJSON_AddNumberToObject(root,"local",lib->items[lib->local].id) &&
        cJSON_AddBoolToObject(root,"localSlim",lib->local_slim) &&
        cJSON_AddBoolToObject(root,"defaultStar",lib->items[0].star) &&
        cJSON_AddBoolToObject(root,"profileStar",lib->items[1].star);
    for(int i=SKIN_IMPORTED;ok && i<lib->count;i++) {
        const SkinItem *item=&lib->items[i];
        cJSON *obj=cJSON_CreateObject();
        ok=obj && cJSON_AddItemToArray(array,obj) && cJSON_AddNumberToObject(obj,"id",item->id) &&
            cJSON_AddStringToObject(obj,"name",item->name) && cJSON_AddBoolToObject(obj,"star",item->star) &&
            cJSON_AddBoolToObject(obj,"slim",item->slim) && cJSON_AddBoolToObject(obj,"legacy",item->legacy);
    }
    char *raw=ok?cJSON_PrintUnformatted(root):NULL;
    cJSON_Delete(root);
    if(!raw) return false;
    char path[1200],tmp[1200];
    SDL_snprintf(path,sizeof path,"%swardrobe/library.json",data_root);
    SDL_snprintf(tmp,sizeof tmp,"%s.tmp",path);
    size_t size=SDL_strlen(raw);
    ok=size<=MAX_LIBRARY && SDL_SaveFile(tmp,raw,size);
    if(ok) {
        ok=SDL_RenamePath(tmp,path);
#ifdef _WIN32
        // A scanner can briefly hold either file during a batch of dropped PNGs.
        for(int delay=2;!ok && delay<=8;delay*=2) {
            SDL_Delay(delay);
            ok=SDL_RenamePath(tmp,path);
        }
#endif
    }
    cJSON_free(raw);
    return ok;
}

const char *skins_import(SkinLibrary *lib,const char *path)
{
    SDL_Surface *s=read_png(path);
    if(!s) return "Choose a 64 x 64 or 64 x 32 PNG up to 1 MB.";
    const char *base=path;
    for(const char *p=path;*p;p++) if(*p=='/' || *p=='\\') base=p+1;
    char name[96];
    SDL_utf8strlcpy(name,base,sizeof name);
    char *ext=SDL_strrchr(name,'.');
    if(ext && !SDL_strcasecmp(ext,".png")) *ext=0;
    Uint8 r,g,b,a;
    bool slim=s->h==64 && SDL_ReadSurfacePixel(s,54,20,&r,&g,&b,&a) && !a;
    const char *error=skins_copy(lib,s,*name?name:"Skin",slim);
    SDL_DestroySurface(s);
    return error;
}

const char *skins_copy(SkinLibrary *lib,SDL_Surface *s,const char *name,bool slim)
{
    if(!s) return "Unable to read the skin.";
    const char *error="Could not save this skin in AppData.";
    if(!lib->readonly && reserve(lib) && folder()) {
        SkinItem item={.legacy=s->h==32,.slim=slim && s->h==64};
        SDL_utf8strlcpy(item.name,name,sizeof item.name);
        int id=lib->items[lib->count-1].id;
        char target[1200];
        SDL_PathInfo info;
        while(id<SDL_MAX_SINT32) {
            file_path(target,++id);
            if(SDL_GetPathInfo(target,&info)) continue;
            for(int i=0;i<lib->count;i++) if(!SDL_strcasecmp(lib->items[i].name,item.name)) {
                char suffix[20];
                SDL_snprintf(suffix,sizeof suffix," (%d)",id);
                SDL_utf8strlcpy(item.name,name,sizeof item.name-SDL_strlen(suffix));
                SDL_strlcat(item.name,suffix,sizeof item.name);
                break;
            }
            if(IMG_SavePNG(s,target)) {
                item.id=id;
                lib->items[lib->count++]=item;
                if(skins_save(lib)) error=NULL;
                else { lib->count--; SDL_RemovePath(target); }
            }
            break;
        }
    }
    return error;
}

bool skins_remove(SkinLibrary *lib,int index)
{
    if(index<SKIN_IMPORTED || index>=lib->count || index==lib->local) return false;
    SkinItem removed=lib->items[index];
    size_t bytes=(lib->count-index-1)*sizeof removed;
    SDL_memmove(lib->items+index,lib->items+index+1,bytes);
    lib->count--;
    if(lib->local>index) lib->local--;
    if(!skins_save(lib)) {
        SDL_memmove(lib->items+index+1,lib->items+index,bytes);
        lib->items[index]=removed;
        lib->count++;
        if(lib->local>=index) lib->local++;
        return false;
    }
    char path[1200];
    file_path(path,removed.id);
    SDL_RemovePath(path);
    return true;
}
