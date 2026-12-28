#include "clearing.h"
#include "settings.h"

// The middle of the stage is (0,0), directly between the player's boots.
// Paint at forest-pixel resolution once, then let SDL scale it with nearest sampling.
enum { HALF=160, ABOVE=42, BELOW=44, STRIP=32 };
static SDL_Texture *ground[THEMES],*light;

enum {
    NIGHT, DEEP, EARTH, STONE, EDGE, ROOT, MOSS, GRASS, LEAF, TIP,
    PATH, TRACK, GLINT, SHADOW, SHADE,
    // Mushroom sprite inks, from the deepest rim to the luminous spots.
    CAP, BASE, RED, CORAL, PINK, PEACH, CREAM, WHITE, INKS
};
typedef struct {
    SDL_Surface *surface;
    Uint64 seed;
    Uint32 palette[INKS];
} Brush;
static const Uint32 pigments[INKS]={
    0x0c0911,0x190f1c,0x271420,0x371b29,0x45202f,0x5f2834,
    0x702637,0xa63744,0xd5474a,0xfe8b68,
    0x893442,0x9c3e46,0xee655b,0x3c1625,0x1a0d19,
    0x430f25,0x801733,0xc5273d,0xf53738,0xff6851,0xffaa74,0xffdfa6,0xfff6e2
};

static int roll(Brush *b,int n) { return SDL_rand_r(&b->seed,n); }
static void dab(Brush *b,int x,int y,int w,int h,int ink) {
    SDL_Rect rect={HALF+x,ABOVE+y,w,h};
    SDL_FillSurfaceRect(b->surface,&rect,b->palette[ink]);
}

static void oval(Brush *b,int x,int y,int rx,int ry,int ink) {
    for(int j=-ry;j<=ry;j++) {
        float t=j/(ry+.35f);
        int half=(int)SDL_roundf(rx*SDL_sqrtf(1-t*t));
        dab(b,x-half,y+j,2*half,1,ink);
    }
}

static void tuft(Brush *b,int x,int y,int h,int shade) {
    int dir=roll(b,2)?1:-1;
    for(int i=-1;i<=1;i++) {
        int n=(i?1+roll(b,h):h+1);
        for(int j=0;j<n;j++) {
            int dx=i*(1+j/2)+(j*dir)/4;
            int c=j==n-1?shade+2:j>=n/2?shade+1:shade;
            dab(b,x+dx,y-j,1,1,c);
        }
    }
}

static void stone(Brush *b,int x,int y,int size) {
    dab(b,x-size,y-size+2,2*size,size,NIGHT);
    dab(b,x-size+2,y-size,2*size-4,size+2,DEEP);
    dab(b,x-size+1,y-size+1,size,size-2,EARTH);
    dab(b,x-size+2,y-size,size-1,2,STONE);
    dab(b,x-size+2,y-size,size/2+1,1,ROOT);
    dab(b,x-size+1,y-size+2,2,size/2,STONE);
}

static void fern(Brush *b,int x,int y,int dir,int height) {
    for(int j=0;j<height;j++) {
        int xx=x+dir*(j/3);
        dab(b,xx,y-j,1,2,ROOT);
        if(j>2 && j%3==0) {
            int n=SDL_min(4,height-j);
            for(int i=1;i<=n;i++) {
                dab(b,xx+i,y-j-i/2,1,2,STONE);
                dab(b,xx-i,y-j-i/2-1,1,2,EDGE);
            }
            dab(b,xx-n,y-j-n/2-1,1,1,MOSS);
        }
    }
}

static void hillside(Brush *b) {
    // Layer small clusters of rock, earth and moss rather than single-pixel noise.
    for(int x=-HALF;x<HALF;x+=4) {
        int y=4;
        dab(b,x,y,4,BELOW,NIGHT);
        dab(b,x,y,4,16+roll(b,12),DEEP);
        dab(b,x,y,4,6+roll(b,8),EARTH);
        if(roll(b,3)) dab(b,x,y+1,4,2+roll(b,5),STONE);
        if(!roll(b,3)) dab(b,x+1,y+11+roll(b,5),2,2,EARTH);
    }
    for(int i=0;i<190;i++) {
        int x=roll(b,278)-139,y=10+roll(b,22);
        dab(b,x,y,2+roll(b,5),1+roll(b,3),y<20?DEEP:NIGHT);
    }
    for(int x=-HALF;x<HALF;x+=2) {
        int r=SDL_abs(x),back=-8;
        int front=5;
        if(r>22 && roll(b,3)) tuft(b,x,back,2+roll(b,5),roll(b,2)?EDGE:ROOT);
        // Back grass, flattened center, then a ragged overhanging turf edge.
        dab(b,x,back,2,front-back+3+roll(b,3),SHADOW);
        dab(b,x,back,2,front-back+1+roll(b,3),r>96?EDGE:ROOT);
        dab(b,x,back,2,front-back,r>94?ROOT:MOSS);
        dab(b,x,back,2,1,r>95?MOSS:roll(b,2)?LEAF:GRASS);
        if(r<42) dab(b,x,back+2,2,front-back-3,r<30?TRACK:PATH);
        dab(b,x,front-1,2,1+roll(b,3),r>100?ROOT:roll(b,2)?MOSS:GRASS);
        if(r<98 && !roll(b,3)) dab(b,x,front-1,2,1,LEAF);
        if(!roll(b,6)) {
            int len=3+roll(b,8);
            dab(b,x,front+1,1,len,EDGE);
            dab(b,x+1,front+1,1,len/2,ROOT);
            dab(b,x,front,1,len/3,MOSS);
        }
    }
    for(int i=0;i<216;i++) {
        int x=roll(b,226)-113,y=roll(b,9)-6;
        int c=SDL_abs(x)>83?EDGE:SDL_abs(x)<40?PATH:ROOT;
        if(!roll(b,3)) c=SDL_abs(x)<90?roll(b,4)?GRASS:GLINT:MOSS;
        dab(b,x,y,1+roll(b,5),1,c);
    }
    for(int x=-131;x<132;x+=3) {
        if(SDL_abs(x)<29 || roll(b,3)==0) continue;
        int y=-roll(b,5);
        tuft(b,x,y,1+roll(b,4),SDL_abs(x)>92?EDGE:roll(b,2)?MOSS:ROOT);
    }
    // Outcrops break up the grass line where the clearing meets the forest.
    stone(b,-105,1,9);
    stone(b,-116,3,6);
    stone(b,108,0,6);
    stone(b,114,2,4);
    fern(b,-114,1,-1,14);
    fern(b,-97,2,1,8);
    fern(b,114,0,1,16);
    fern(b,120,2,1,11);
    fern(b,104,2,-1,8);
    for(int i=0;i<22;i++) {
        int x=roll(b,60)-30;
        dab(b,x,roll(b,9)-6,roll(b,4)+1,1,roll(b,2)?PATH:GRASS);
    }
    // A soft contact shadow with stepped edges stays under both feet during rotation.
    oval(b,0,1,23,3,MOSS);
    oval(b,0,1,19,3,SHADOW);
    oval(b,0,1,15,2,SHADE);
}

// Pixel stencils are drawn bottom aligned. Different silhouettes keep the little
// clumps distinct even at the minimum window size.
static const char *const large[]={
    "......45554......",
    "....454447754....",
    "...44433376334...",
    "..4577333333323..",
    "..4676333222772..",
    ".333333772227621.",
    ".222222662222211.",
    "22111111111111110",
    "11566556556556511",
    ".567767677676765.",
    "...15567776551...",
    ".......6762......",
    ".......6751......",
    ".......6741......",
    "......45731......",
    "......34421......",
    ".....1222110....."
};
static const char *const medium[]={
    "....5554...",
    "..4567344..",
    ".477443334.",
    ".364433762.",
    "43332223221",
    "22155555111",
    ".567767665.",
    "....6751...",
    "....6741...",
    "....5531...",
    "...23210..."
};
static const char *const small[]={
    "..554..",
    ".46334.",
    "4332762",
    "2155511",
    ".67765.",
    "...64..",
    "...42.."
};
typedef struct { int x,y,kind; } Cluster;
static const Cluster fungi[]={
    {-74,2,2},{-60,4,1},{-87,3,0},
    {62,0,1},{78,4,2},{91,3,0},{53,5,0},
    {-142,0,1},{-132,4,0},{133,1,1},{145,4,0}
};

static void mushroom(Brush *b,Cluster m) {
    const char *const *sprite=m.kind==2?large:m.kind==1?medium:small;
    int h=m.kind==2?SDL_arraysize(large):m.kind==1?SDL_arraysize(medium):SDL_arraysize(small);
    int w=(int)SDL_strlen(sprite[0]);
    oval(b,m.x,m.y,w/2+2,1,SHADOW);
    for(int i=0;i<h;i++) for(int j=0;j<w;j++) {
        char c=sprite[i][m.x<0?j:w-1-j];
        if(c!='.') dab(b,m.x+j-w/2,m.y-h+1+i,1,1,CAP+c-'0');
    }
    dab(b,m.x-2,m.y,2,1,GRASS);
}

static SDL_Texture *landscape(SDL_Renderer *r,int theme) {
    Brush b={.seed=322,.surface=SDL_CreateSurface(HALF*2+STRIP,ABOVE+BELOW,SDL_PIXELFORMAT_ARGB8888)};
    if(!b.surface) return NULL;
    SDL_ClearSurface(b.surface,0,0,0,0);
    for(int i=0;i<INKS;i++) {
        Uint32 rgb=pigments[i],color=tint(rgb,theme);
        if(theme==8) {
            // Preserve cap spots and gills even when hue is removed.
            int gray=((rgb>>16)*5+((rgb>>8)&255)*3+(rgb&255)*2)/10;
            color=gray*0x010101;
        }
        b.palette[i]=0xff000000u|color;
    }
    hillside(&b);
    for(int i=0;i<74;i++) {
        int x=roll(&b,256)-128;
        if(SDL_abs(x)<53) continue;
        int y=4+roll(&b,4);
        tuft(&b,x,y,1+roll(&b,3),SDL_abs(x)<88?ROOT:STONE);
    }
    // Dark foreground fronds along the lower edge.
    for(int sign=-1;sign<=1;sign+=2) for(int i=66;i<HALF;i+=2) {
        int y=24+roll(&b,7);
        dab(&b,i*sign,y,2,BELOW,NIGHT);
        if(roll(&b,2)) tuft(&b,i*sign,y,2+roll(&b,6),NIGHT);
    }
    fern(&b,-78,29,-1,12);
    fern(&b,93,33,1,13);
    fern(&b,86,33,-1,8);
    for(int side=-1;side<=1;side+=2) for(int i=124;i<HALF;i+=2) {
        int x=side*i;
        dab(&b,x,roll(&b,10)-6,2+roll(&b,3),1,roll(&b,3)?EDGE:MOSS);
        if(roll(&b,3)==0) tuft(&b,x,4,2+roll(&b,3),STONE);
    }
    // Keep an undecorated strip for wide windows so the caps never repeat.
    SDL_Rect tile={0,0,STRIP,b.surface->h},spare={2*HALF,0,STRIP,b.surface->h};
    SDL_SetSurfaceBlendMode(b.surface,SDL_BLENDMODE_NONE);
    SDL_BlitSurface(b.surface,&tile,b.surface,&spare);
    for(int side=-1;side<=1;side+=2) {
        fern(&b,side*152,-2,side,12);
        for(int x=124;x<HALF-3;x+=2) {
            tuft(&b,side*x,-5,3+roll(&b,6),ROOT);
            if(x<129 || x>147) tuft(&b,side*x,4,3+roll(&b,4),MOSS);
        }
    }
    for(int i=0;i<SDL_arraysize(fungi);i++) mushroom(&b,fungi[i]);
    SDL_SetSurfaceBlendMode(b.surface,SDL_BLENDMODE_BLEND);
    SDL_Texture *t=SDL_CreateTextureFromSurface(r,b.surface);
    SDL_DestroySurface(b.surface);
    if(t) SDL_SetTextureScaleMode(t,SDL_SCALEMODE_NEAREST);
    return t;
}

static SDL_Texture *make_light(SDL_Renderer *r) {
    SDL_Surface *s=SDL_CreateSurface(64,64,SDL_PIXELFORMAT_RGBA32);
    if(!s) return NULL;
    for(int j=0;j<64;j++) for(int i=0;i<64;i++) {
        float x=(i-31.5f)/32,y=(j-31.5f)/32;
        float falloff=SDL_max(0.f,1.f-SDL_sqrtf(x*x+y*y));
        SDL_WriteSurfacePixel(s,i,j,255,255,255,(Uint8)(255*falloff*falloff));
    }
    SDL_Texture *t=SDL_CreateTextureFromSurface(r,s);
    SDL_DestroySurface(s);
    if(t) {
        SDL_SetTextureBlendMode(t,SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(t,SDL_SCALEMODE_LINEAR);
    }
    return t;
}

static void halo(SDL_Renderer *r,float x,float y,float rx,float ry,Uint8 alpha) {
    SDL_SetTextureAlphaMod(light,alpha);
    SDL_RenderTexture(r,light,NULL,&(SDL_FRect){x-rx,y-ry,rx*2,ry*2});
}

void draw_clearing(SDL_Renderer *r,SDL_FRect scene,float center,float foot,int theme,float seconds) {
    if(theme<0 || theme>=THEMES) theme=0;
    if(!ground[theme]) ground[theme]=landscape(r,theme);
    if(!light) light=make_light(r);
    if(!ground[theme]) return;
    // Both tabs use the same pixel size. Only the ground origin follows the player.
    float u=SDL_min(scene.h/160,scene.w/310);
    if(u<=0) return;
    float cx=scene.x+center,cy=scene.y+foot;
    float left=SDL_min(HALF,center/u),right=SDL_min(HALF,(scene.w-center)/u);
    float below=SDL_min(BELOW,(scene.h-foot)/u);
    SDL_FRect src={HALF-left,0,left+right,ABOVE+below};
    SDL_FRect dst={cx-left*u,cy-ABOVE*u,src.w*u,src.h*u};
    SDL_RenderTexture(r,ground[theme],&src,&dst);
    // Extend only the outer grass and soil, keeping the mushrooms at their original scale.
    for(int dir=-1;dir<=1;dir+=2) {
        float extent=dir<0?center:scene.w-center;
        for(float offset=HALF*u;offset<extent;offset+=STRIP*u) {
            float width=SDL_min(STRIP*u,extent-offset);
            SDL_FRect strip={2*HALF,0,width/u,src.h};
            SDL_FRect side={dir<0?cx-offset-width:cx+offset,dst.y,width,dst.h};
            SDL_RenderTexture(r,ground[theme],&strip,&side);
        }
    }
    if(below==BELOW) {
        Uint32 c=tint(pigments[NIGHT],theme);
        SDL_SetRenderDrawColor(r,c>>16,c>>8,c,255);
        SDL_RenderFillRect(r,&(SDL_FRect){scene.x,cy+below*u,scene.w,scene.h-foot-below*u});
    }
    if(!light) return;
    Uint32 color=theme==8?0xbababa:tint(0xff4630,theme);
    SDL_SetTextureColorMod(light,color>>16,color>>8,color);
    for(int i=0;i<SDL_arraysize(fungi);i++) {
        Cluster m=fungi[i];
        float x=cx+(m.x+.5f)*u,y=cy+(m.y+.5f)*u;
        float size=u*(m.kind==2?1:m.kind==1?.72f:.48f);
        float pulse=.91f+.09f*SDL_sinf(seconds*1.65f+i*2.7f);
        halo(r,x,y-9*size,24*size,22*size,(Uint8)(79*pulse));
        halo(r,x,y,18*size,5*size,(Uint8)(112*pulse));
        if(m.kind && u>1) {
            // A few spores drift above the caps, independent of the forest dust.
            Uint32 spark=tint(0xffbe87,theme);
            for(int j=0;j<3;j++) {
                float t=SDL_fmodf(seconds*(.16f+.02f*j)+.34f*j+.21f*i,1.f);
                float dx=11*SDL_sinf(i*3.2f+j*4.4f+2*t);
                float d=SDL_max(1.f,SDL_roundf(size*.72f));
                SDL_FRect pixel={SDL_roundf(x+dx*size),SDL_roundf(y-(15+16*t)*size),d,d};
                SDL_SetRenderDrawColor(r,spark>>16,spark>>8,spark,(Uint8)(225*SDL_sinf(t*SDL_PI_F)));
                SDL_RenderFillRect(r,&pixel);
            }
        }
    }
}

void destroy_clearing(void) {
    for(int i=0;i<THEMES;i++) {
        SDL_DestroyTexture(ground[i]);
        ground[i]=NULL;
    }
    SDL_DestroyTexture(light);
    light=NULL;
}
