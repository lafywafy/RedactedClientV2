#include "clearing.h"
#include "settings.h"
#include "nametag.h"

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
        float pulse=.5f+.5f*SDL_sinf(seconds*(1.55f+.13f*(i%4))+i*2.7f);
        halo(r,x,y-9*size,(21+6*pulse)*size,(19+6*pulse)*size,(Uint8)(42+76*pulse));
        halo(r,x,y,18*size,5*size,(Uint8)(62+78*pulse));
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

// Home uses one small nearest-sampled sheet. Repaint it only on an accent change.
static SDL_Texture *props;
static int props_theme=-1;
static SDL_FRect board;
SDL_FRect sign_bounds(void) { return board; }

static void fill(SDL_Surface *s,int x,int y,int w,int h,Uint32 rgb) {
    SDL_FillSurfaceRect(s,&(SDL_Rect){x,y,w,h},0xff000000u|rgb);
}

static void paint_sign(SDL_Surface *s,int theme) {
    Uint32 dark=0x1b1018,edge=tint(0xff925e,theme),glow=tint(0xff5346,theme);
    // Two planks cut to a point, with end grain and metal fasteners.
    fill(s,30,0,9,44,dark);
    fill(s,31,1,7,42,0x542a24);
    fill(s,31,1,1,41,0x9b5738);
    fill(s,33,1,2,41,0x743c2b);
    fill(s,36,23,1,10,0x392020);
    fill(s,31,22,7,4,0x361a1a);
    fill(s,31,1,7,1,edge);
    fill(s,31,37,1,5,glow);
    for(int y=0;y<21;y++) {
        int d=SDL_abs(y-10),left=d==10?2:d==9?1:0;
        fill(s,left,y+4,76-d-left,1,dark);
        if(d>8) continue;
        fill(s,2,y+4,71-d,1,y<10?0x85422c:0x673020);
        fill(s,3,y+4,68-d,1,y<10?0x663121:0x50231e);
        fill(s,72-d,y+4,2,1,y<=10?edge:0x9b5137);
        fill(s,1,y+4,1,1,0xa35e39);
    }
    fill(s,2,5,64,1,edge);
    fill(s,3,6,59,1,0x9d5736);
    fill(s,2,14,64,1,0x371919);
    fill(s,2,15,62,1,0x783c28);
    fill(s,2,22,63,1,0x8e482c);
    Uint64 seed=227;
    for(int i=0;i<36;i++) {
        int x=4+SDL_rand_r(&seed,51),y=7+SDL_rand_r(&seed,15);
        fill(s,x,y,2+SDL_rand_r(&seed,8),1,y%2?0x54261d:0x773923);
    }
    for(int y=8;y<=19;y+=11) {
        fill(s,3,y,3,3,dark);
        fill(s,3,y,2,2,0xa68062);
        fill(s,3,y,1,1,0xffddb4);
    }
    for(int j=-4;j<=4;j++) {
        fill(s,66-SDL_abs(j),14+j,3,1,glow);
        fill(s,66-SDL_abs(j),14+j,1,1,edge);
    }
    paint_sign_text(s,34,11,"Quick Join",0xff281214);
    paint_sign_text(s,34,10,"Quick Join",0xff000000u|tint(0xffedcb,theme));
    // Grass in front of the post ties it into the edge of the clearing.
    for(int i=0;i<8;i++) {
        int x=27+2*i,h=2+SDL_rand_r(&seed,4);
        for(int j=0;j<h;j++) fill(s,x+(i%2?1:-1)*j/2,45-j,2,1,
            tint(j==h-1?0xc74842:j>1?0x772634:0x40172a,theme));
    }
}

static void paint_cat(SDL_Surface *s,int theme) {
    // A charcoal tuxedo cat with a lit ear rim, cream socks and a knotted scarf.
    const Uint32 inks[]={0x150f1b,0x241d2c,0x372d40,0x554051,0x826071,
        0xb69b9c,0xedd4c4,0xfff1de,tint(0xff5346,theme),tint(0xffb073,theme),
        tint(0x9c2036,theme),tint(0xffebad,theme)};
    static const char *const cat[]={
        "...88..............88.....",
        "...098............890.....",
        "...0288..........8820.....",
        "...02838........83210.....",
        "...029348888888843810.....",
        "...029822333332228a10.....",
        "...032222222222222210.....",
        "..83222222222222222110....",
        "..82222222222222222110....",
        "..82220002222220002110....",
        ".83229b00222229b0021110...",
        ".8222990022222990021110...",
        ".8222000225552200021110...",
        ".8222222677007762221110...",
        "..82222677755776621110....",
        "...822267777776661110.....",
        "....098222666661110.......",
        ".....09988888888880.......",
        ".....0888888888aaa00......",
        "....082aaaaaaa0888210.....",
        "....082677776208982110....",
        "....832667766208982110....",
        "....8222666622088821110...",
        "....82222662220aaa21110...",
        "....82222222222222221110..",
        "....83222212222211111110..",
        "....83222212222122332110..",
        "....83222112222123322110..",
        "....82222112222122221110..",
        "....82222112222122211110..",
        "...09666511666515551110...",
        "...87777617777666655110...",
        "...0666650666655555100....",
        "....0000000000000000......"
    };
    for(int y=0;y<SDL_arraysize(cat);y++) for(int x=0;cat[y][x];x++) {
        int c=cat[y][x];
        if(c!='.') fill(s,80+x,y,1,1,inks[c>='a'?c-'a'+10:c-'0']);
    }
    // Closed eyes and curled tail are separate tiles on the same sheet.
    for(int x=0;x<2;x++) {
        fill(s,80+7*x,36,5,4,inks[2]);
        fill(s,81+7*x,38,3,1,inks[0]);
    }
    for(int j=0;j<14;j++) {
        int x=108+SDL_min(j,9),y=29-SDL_max(0,j-6);
        fill(s,x,y,6,4,inks[0]);
    }
    for(int j=0;j<14;j++) {
        int x=109+SDL_min(j,9),y=30-SDL_max(0,j-6);
        fill(s,x,y,4,2,inks[j>10?6:j%5>2?1:2]);
        fill(s,x,y,1,1,inks[j>10?7:3]);
    }
}

static SDL_Texture *make_props(SDL_Renderer *r,int theme) {
    SDL_Surface *s=SDL_CreateSurface(128,48,SDL_PIXELFORMAT_ARGB8888);
    if(!s) return NULL;
    SDL_ClearSurface(s,0,0,0,0);
    paint_sign(s,theme);
    paint_cat(s,theme);
    if(theme==8) {
        for(int y=0;y<s->h;y++) {
            Uint32 *row=(Uint32 *)((Uint8 *)s->pixels+y*s->pitch);
            for(int x=0;x<s->w;x++) {
                Uint32 c=row[x];
                int gray=(((c>>16)&255)*3+((c>>8)&255)*6+(c&255))/10;
                row[x]=(c&0xff000000u)|gray*0x010101;
            }
        }
    }
    SDL_Texture *t=SDL_CreateTextureFromSurface(r,s);
    SDL_DestroySurface(s);
    if(t) SDL_SetTextureScaleMode(t,SDL_SCALEMODE_NEAREST);
    return t;
}

void draw_fireflies(SDL_Renderer *r,float w,float foot,float u,int theme,float time,int count) {
    if(!light) return;
    Uint32 color=tint(0xff673a,theme),core=tint(0xffe6a2,theme);
    SDL_SetTextureColorMod(light,color>>16,color>>8,color);
    for(int i=0;i<count;i++) {
        float phase=i*2.39996f,t=time*(.41f+.04f*(i%4));
        float distance=36*u+(.08f+(i*29%79)*.01f)*(w*.5f-36*u);
        float x=w*.5f+(i%2?1:-1)*distance+8*u*SDL_sinf(t+phase);
        float y=foot*(.25f+.076f*((i/2+i%2*3)%8))+6*u*SDL_sinf(t*1.6f+phase*2);
        float a=.5f+.5f*SDL_sinf(phase+time*(1.15f+.17f*(i%5)));
        float radius=(4+4*a)*u;
        halo(r,x,y,radius,radius,(Uint8)(162*a));
        float d=SDL_max(1.f,SDL_roundf(u*(i%3?.87f:1.26f)));
        SDL_SetRenderDrawColor(r,core>>16,core>>8,core,(Uint8)(245*a));
        SDL_RenderFillRect(r,&(SDL_FRect){SDL_roundf(x-d/2),SDL_roundf(y-d/2),d,d});
    }
}

void draw_home_details(SDL_Renderer *r,int w,int h,float foot,int theme,float seconds) {
    float u=SDL_min(h/160.f,w/310.f);
    draw_fireflies(r,w,foot,u,theme,seconds,16);
    if(!props || theme!=props_theme) {
        SDL_DestroyTexture(props);
        props=make_props(r,theme);
        props_theme=theme;
    }
    if(!props) return;
    SDL_Window *window=SDL_GetRenderWindow(r);
    float density=SDL_GetWindowPixelDensity(window);
    SDL_Rect vp;
    SDL_GetRenderViewport(r,&vp);
    SDL_FRect sign={w*.5f-135*u,foot-46*u,76*u,46*u};
    board=(SDL_FRect){(vp.x+sign.x)/density,(vp.y+sign.y+4*u)/density,sign.w/density,21*u/density};
    float mx,my;
    SDL_GetMouseState(&mx,&my);
    bool hot=SDL_GetMouseFocus()==window && SDL_PointInRectFloat(&(SDL_FPoint){mx,my},&board);
    if(hot && light) halo(r,sign.x+35*u,sign.y+14*u,53*u,25*u,100);
    Uint8 shade=hot?255:224;
    SDL_SetTextureColorMod(props,shade,shade,shade);
    SDL_RenderTexture(r,props,&(SDL_FRect){0,0,76,46},&sign);
    SDL_SetTextureColorMod(props,255,255,255);
    float x=w*.5f+94*u,y=foot-32*u;
    SDL_SetRenderDrawColor(r,16,8,19,182);
    SDL_RenderFillRect(r,&(SDL_FRect){x+u,y+32*u,26*u,2*u});
    SDL_RenderFillRect(r,&(SDL_FRect){x+4*u,y+34*u,20*u,u});
    SDL_RenderTextureRotated(r,props,&(SDL_FRect){108,22,15,11},
        &(SDL_FRect){x+19*u,y+21*u,15*u,11*u},-9+10*SDL_sinf(seconds*1.9f),
        &(SDL_FPoint){0,9*u},SDL_FLIP_NONE);
    SDL_RenderTexture(r,props,&(SDL_FRect){80,0,26,34},&(SDL_FRect){x,y,26*u,34*u});
    if(SDL_fmodf(seconds+1.1f,4.7f)<.16f)
        SDL_RenderTexture(r,props,&(SDL_FRect){80,36,12,4},&(SDL_FRect){x+5*u,y+9*u,12*u,4*u});
}

void destroy_clearing(void) {
    SDL_DestroyTexture(props);
    props=NULL;
    for(int i=0;i<THEMES;i++) {
        SDL_DestroyTexture(ground[i]);
        ground[i]=NULL;
    }
    SDL_DestroyTexture(light);
    light=NULL;
}
