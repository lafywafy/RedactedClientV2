#include "nametag.h"
#include <SDL3_image/SDL_image.h>
#include <zlib.h>

typedef struct { Uint8 width,rows[9]; } Glyph;

// Redacted Client V1 PlayerNameTag.cs fallback, one bit per pixel.
static const Glyph fallback[128]={
    ['A']={5,{14,17,31,17,17,17,17}},
    ['B']={5,{30,17,30,17,17,17,30}},
    ['C']={5,{14,17,16,16,16,17,14}},
    ['D']={5,{30,17,17,17,17,17,30}},
    ['E']={5,{31,16,30,16,16,16,31}},
    ['F']={5,{31,16,30,16,16,16,16}},
    ['G']={5,{14,17,16,23,17,17,14}},
    ['H']={5,{17,17,31,17,17,17,17}},
    ['I']={3,{7,2,2,2,2,2,7}},
    ['J']={5,{1,1,1,1,1,17,14}},
    ['K']={5,{17,18,28,18,17,17,17}},
    ['L']={5,{16,16,16,16,16,16,31}},
    ['M']={5,{17,27,21,17,17,17,17}},
    ['N']={5,{17,25,21,19,17,17,17}},
    ['O']={5,{14,17,17,17,17,17,14}},
    ['P']={5,{30,17,30,16,16,16,16}},
    ['Q']={5,{14,17,17,17,17,18,13}},
    ['R']={5,{30,17,30,18,17,17,17}},
    ['S']={5,{15,16,16,14,1,1,30}},
    ['T']={5,{31,4,4,4,4,4,4}},
    ['U']={5,{17,17,17,17,17,17,14}},
    ['V']={5,{17,17,17,17,17,10,4}},
    ['W']={5,{17,17,17,17,21,27,17}},
    ['X']={5,{17,10,4,10,17,17,17}},
    ['Y']={5,{17,10,4,4,4,4,4}},
    ['Z']={5,{31,1,2,4,8,16,31}},
    ['a']={5,{0,0,14,1,15,17,15}},
    ['b']={5,{16,16,30,17,17,17,30}},
    ['c']={5,{0,0,15,16,16,16,15}},
    ['d']={5,{1,1,15,17,17,17,15}},
    ['e']={5,{0,0,14,17,31,16,15}},
    ['f']={4,{3,4,14,4,4,4,4}},
    ['g']={5,{0,0,15,17,17,17,15,1,30}},
    ['h']={5,{16,16,30,17,17,17,17}},
    ['i']={1,{1,0,1,1,1,1,1}},
    ['j']={5,{1,0,1,1,1,1,1,17,14}},
    ['k']={4,{8,8,9,10,12,10,9}},
    ['l']={2,{2,2,2,2,2,2,1}},
    ['m']={5,{0,0,26,21,21,17,17}},
    ['n']={5,{0,0,30,17,17,17,17}},
    ['o']={5,{0,0,14,17,17,17,14}},
    ['p']={5,{0,0,30,17,17,17,30,16,16}},
    ['q']={5,{0,0,15,17,17,17,15,1,1}},
    ['r']={5,{0,0,22,25,16,16,16}},
    ['s']={5,{0,0,15,16,14,1,30}},
    ['t']={3,{2,2,7,2,2,2,1}},
    ['u']={5,{0,0,17,17,17,17,15}},
    ['v']={5,{0,0,17,17,17,10,4}},
    ['w']={5,{0,0,17,17,21,21,10}},
    ['x']={5,{0,0,17,10,4,10,17}},
    ['y']={5,{0,0,17,17,17,17,15,1,30}},
    ['z']={5,{0,0,31,2,4,8,31}},
    ['0']={5,{14,17,19,21,25,17,14}},
    ['1']={5,{4,12,4,4,4,4,31}},
    ['2']={5,{14,17,1,6,8,16,31}},
    ['3']={5,{14,17,1,6,1,17,14}},
    ['4']={5,{3,5,9,17,31,1,1}},
    ['5']={5,{31,16,30,1,1,17,14}},
    ['6']={5,{6,8,16,30,17,17,14}},
    ['7']={5,{31,17,1,2,4,4,4}},
    ['8']={5,{14,17,17,14,17,17,14}},
    ['9']={5,{14,17,17,15,1,2,12}},
    ['_']={5,{0,0,0,0,0,0,31}},
    ['?']={5,{14,17,1,2,4,0,4}},
};

static Glyph fonts[2][128];
static bool loaded[2];
static SDL_Texture *plate;
static char cached_name[33];
static const Glyph *cached_font;

static Uint16 u16(const Uint8 *p) { return p[0] | (p[1]<<8); }
static Uint32 u32(const Uint8 *p) { return u16(p) | ((Uint32)u16(p+2)<<16); }

static const char font_path[]="assets/minecraft/textures/font/ascii.png";

// Only read the requested entry from a standard single-volume game JAR.
// Skip unsupported layouts (e.g. ZIP64) and use the built-in font instead.
static SDL_Surface *read_entry(SDL_IOStream *file,const Uint8 *entry,Uint32 directory)
{
    Uint32 packed=u32(entry+20),size=u32(entry+24),offset=u32(entry+42);
    Uint16 method=u16(entry+10);
    if((u16(entry+8)&1) || (method!=0 && method!=8) || size<24 || size>131072 ||
       !packed || packed>132096 || offset>=directory) return NULL;
    Uint8 local[30+sizeof(font_path)-1];
    if(SDL_SeekIO(file,offset,SDL_IO_SEEK_SET)<0 ||
       SDL_ReadIO(file,local,sizeof local)!=sizeof local || u32(local)!=0x04034b50 ||
       u16(local+8)!=method || u16(local+26)!=sizeof(font_path)-1 ||
       SDL_memcmp(local+30,font_path,sizeof(font_path)-1)) return NULL;
    Uint16 extra=u16(local+28);
    if((Uint64)offset+sizeof local+extra+packed>directory ||
       SDL_SeekIO(file,extra,SDL_IO_SEEK_CUR)<0) return NULL;
    Uint8 *data=SDL_malloc(packed+size);
    if(!data) return NULL;
    SDL_Surface *atlas=NULL;
    if(SDL_ReadIO(file,data,packed)!=packed) goto done;
    Uint8 *png=data;
    if(method==8) {
        png=data+packed;
        z_stream stream={0};
        stream.next_in=data;
        stream.avail_in=packed;
        stream.next_out=png;
        stream.avail_out=size;
        if(inflateInit2(&stream,-MAX_WBITS)!=Z_OK) goto done;
        int result=inflate(&stream,Z_FINISH);
        inflateEnd(&stream);
        if(result!=Z_STREAM_END || stream.total_out!=size) goto done;
    } else if(size!=packed) goto done;
    static const Uint8 header[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,128,0,0,0,128};
    if(SDL_memcmp(png,header,sizeof header) || crc32(0,png,size)!=u32(entry+16)) goto done;
    SDL_IOStream *input=SDL_IOFromConstMem(png,size);
    if(input) {
        atlas=IMG_LoadPNG_IO(input);
        SDL_CloseIO(input);
    }
done:
    SDL_free(data);
    return atlas;
}

static SDL_Surface *read_atlas(SDL_IOStream *file)
{
    Uint8 end[22];
    Sint64 pos=SDL_SeekIO(file,-22,SDL_IO_SEEK_END);
    if(pos<0 || SDL_ReadIO(file,end,22)!=22 || u32(end)!=0x06054b50 ||
       u32(end+4) || u16(end+20)) return NULL;
    Uint32 start=u32(end+16),size=u32(end+12);
    if((Uint64)start+size!=(Uint64)pos || size<46 || size>8*1024*1024 ||
       SDL_SeekIO(file,start,SDL_IO_SEEK_SET)<0) return NULL;
    Uint8 *directory=SDL_malloc(size);
    if(!directory) return NULL;
    SDL_Surface *atlas=NULL;
    if(SDL_ReadIO(file,directory,size)==size) {
        for(size_t i=0;i+46<=size;) {
            const Uint8 *entry=directory+i;
            Uint16 n=u16(entry+28);
            i+=46+n+u16(entry+30)+u16(entry+32);
            if(i>size || u32(entry)!=0x02014b50) break;
            if(n==sizeof(font_path)-1 && !SDL_memcmp(entry+46,font_path,n)) {
                atlas=read_entry(file,entry,start);
                break;
            }
        }
    }
    SDL_free(directory);
    return atlas;
}

static bool load_font(Glyph *glyphs,const char *root,const char *folder,const char *version)
{
    if(!root || !*root) return false;
    char *path=NULL;
    if(SDL_asprintf(&path,"%s/%s/versions/%s/%s.jar",root,folder,version,version)<0) return false;
    SDL_IOStream *file=SDL_IOFromFile(path,"rb");
    SDL_free(path);
    if(!file) return false;
    SDL_Surface *atlas=read_atlas(file);
    SDL_CloseIO(file);
    if(!atlas) return false;
    bool ok=atlas->w==128 && atlas->h==128;
    for(int c=0;c<128 && ok;c++) {
        if(!fallback[c].width) continue;
        Glyph g={0};
        for(int y=0;y<8;y++) for(int x=0;x<8;x++) {
            Uint8 r,b,green,alpha;
            if(SDL_ReadSurfacePixel(atlas,(c%16)*8+x,(c/16)*8+y,&r,&green,&b,&alpha) && alpha) {
                g.rows[y]|=128>>x;
                g.width=SDL_max(g.width,x+1);
            }
        }
        if(!g.width) ok=false;
        for(int y=0;y<8;y++) g.rows[y]>>=8-g.width;
        glyphs[c]=g;
    }
    SDL_DestroySurface(atlas);
    if(ok) SDL_Log("Loaded nametag font for %s",version);
    return ok;
}

void init_nametags(void)
{
#ifdef _WIN32
    const char *root=SDL_getenv("APPDATA"),*game=".minecraft",*client="Redacted Client";
#elif defined(__APPLE__)
    const char *root=SDL_GetUserFolder(SDL_FOLDER_HOME),*game="Library/Application Support/minecraft";
    const char *client="Library/Application Support/Redacted Client";
#else
    const char *root=SDL_GetUserFolder(SDL_FOLDER_HOME),*game=".minecraft",*client=".config/Redacted Client";
#endif
    char *v2=SDL_GetPrefPath(NULL,"Redacted Client V2");
    const char *ids[]={"1.8","26.4"};
    for(int i=0;i<2;i++) {
        char folder[128];
        SDL_snprintf(folder,sizeof folder,"%s/instances/%s",client,ids[i]);
        char instance[32];
        SDL_snprintf(instance,sizeof instance,"instances/%s",ids[i]);
        loaded[i]=load_font(fonts[i],v2,instance,ids[i]) ||
                  load_font(fonts[i],root,folder,ids[i]) || load_font(fonts[i],root,game,ids[i]);
    }
    SDL_free(v2);
}

void destroy_nametags(void)
{
    SDL_DestroyTexture(plate);
    plate=NULL;
    cached_font=NULL;
    cached_name[0]=0;
}

static const Glyph *lookup(const Glyph *font,unsigned char c)
{
    return &font[c<128 && font[c].width?c:'?'];
}

void paint_sign_text(SDL_Surface *surface,int center,int top,const char *label,Uint32 ink)
{
    int width=-1;
    for(const char *s=label;*s;s++) width+=*s==' '?4:lookup(fallback,*s)->width+1;
    int left=center-width/2;
    for(const char *s=label;*s;s++) {
        if(*s==' ') { left+=4; continue; }
        const Glyph *g=lookup(fallback,*s);
        for(int y=0;y<9;y++) for(int x=0;x<g->width;x++)
            if(g->rows[y]&(1<<(g->width-1-x)))
                SDL_FillSurfaceRect(surface,&(SDL_Rect){left+x,top+y,1,1},ink);
        left+=g->width+1;
    }
}

static SDL_Texture *make_plate(SDL_Renderer *r,const char *name,const Glyph *font)
{
    int width=1;
    for(const char *s=name;*s;s++) width+=lookup(font,*s)->width+1;
    SDL_Surface *pixels=SDL_CreateSurface(width,10,SDL_PIXELFORMAT_RGBA32);
    if(!pixels) return NULL;
    SDL_FillSurfaceRect(pixels,NULL,SDL_MapSurfaceRGBA(pixels,0,0,0,64));
    Uint32 white=SDL_MapSurfaceRGB(pixels,255,255,255);
    int left=1;
    for(const char *s=name;*s;s++) {
        const Glyph *g=lookup(font,*s);
        for(int y=0;y<9;y++) {
            Uint32 *row=(Uint32 *)((Uint8 *)pixels->pixels+(y+1)*pixels->pitch);
            for(int x=0;x<g->width;x++)
                if(g->rows[y]&(1<<(g->width-1-x))) row[left+x]=white;
        }
        left+=g->width+1;
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(r,pixels);
    SDL_DestroySurface(pixels);
    if(texture) {
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
    }
    return texture;
}

void draw_nametag(SDL_Renderer *r,const char *name,const char *version,
                  float center,float head_top,float max_width,float model_height)
{
    int i=!SDL_strcmp(version,"26.4");
    const Glyph *font=loaded[i]?fonts[i]:loaded[1-i]?fonts[1-i]:fallback;
    if(!*name) name="steve";
    if(font!=cached_font || SDL_strcmp(name,cached_name)) {
        destroy_nametags();
        plate=make_plate(r,name,font);
        if(!plate) return;
        cached_font=font;
        SDL_strlcpy(cached_name,name,sizeof cached_name);
    }
    float unit=SDL_min(SDL_roundf(model_height/160.f),SDL_floorf(max_width/plate->w));
    unit=SDL_max(1.f,unit);
    float width=unit*plate->w;
    SDL_FRect dst={SDL_roundf(center-width/2),SDL_roundf(head_top-17*unit),width,10*unit};
    SDL_RenderTexture(r,plate,NULL,&dst);
}

