// Landscapes for the two New instance choices.
enum { SKY_W=144, SKY_H=56 };
static SDL_Texture *scenes[2];

static void clear_scenery(void) {
    for(int i=0;i<2;i++) {
        SDL_DestroyTexture(scenes[i]);
        scenes[i]=NULL;
    }
}
static Uint32 mix_rgb(Uint32 a,Uint32 b,float amount) {
    Uint32 color=0;
    for(int i=0;i<=16;i+=8) {
        float from=(a>>i)&255,to=(b>>i)&255;
        color|=(Uint32)SDL_roundf(from+(to-from)*amount)<<i;
    }
    return color;
}
static void pixels(SDL_Surface *s,int x,int y,int w,int h,Uint32 color) {
    SDL_FillSurfaceRect(s,&(SDL_Rect){x,y,w,h},color|0xff000000);
}
static void spruce(SDL_Surface *s,int x,int y,int h,Uint32 color) {
    pixels(s,x,y-h,1,h,color);
    for(int i=2;i<h-1;i++) {
        int half=(i+1)/5+(i%4==0);
        pixels(s,x-half,y-h+i,half*2+1,1,color);
    }
}
static void island(SDL_Surface *s,int x,int y,int r) {
    for(int dx=-r;dx<=r;dx++) {
        int depth=(r-SDL_abs(dx))*3/5+1+(dx*dx%3);
        pixels(s,x+dx,y,1,depth,dx<0?0x342958:0x231e40);
        pixels(s,x+dx,y,1,1,dx<0?0x81d0dd:0x7094cb);
    }
    spruce(s,x+2,y,13,0x231f43);
    spruce(s,x+7,y,8,0x302558);
    pixels(s,x-5,y,2,SKY_H-y,0x5279cc);
    pixels(s,x-5,y,1,12,0x9fe5f8);
}
static SDL_Texture *paint_scenery(bool night) {
    SDL_Surface *s=SDL_CreateSurface(SKY_W,SKY_H,SDL_PIXELFORMAT_ARGB8888);
    if(!s) return NULL;
    Uint64 seed=night?421:29;
    int sun=night?88:86;
    for(int y=0;y<SKY_H;y++) {
        float t=SDL_min(y/36.f,1.f);
        Uint32 color=mix_rgb(night?0x282054:0x491e49,night?0x9f87ec:0xff8167,t);
        if(t>.55f) color=mix_rgb(color,night?0x73c2ef:0xffce81,(t-.55f)/.45f);
        pixels(s,0,y,SKY_W,1,color);
    }
    for(int i=0;i<62;i++) {
        int x=SDL_rand_r(&seed,SKY_W),y=SDL_rand_r(&seed,19);
        pixels(s,x,y,1,1,night?0xddd5ff:0xf79c91);
        if(i%17==0) {
            pixels(s,x-1,y,3,1,0xffeddb);
            pixels(s,x,y-1,1,3,0xffeddb);
        }
    }
    for(int j=-8;j<=8;j++) {
        int radius=(int)SDL_sqrtf(72-j*j);
        pixels(s,sun-radius,19+j,2*radius+1,1,night?0xe0f3ff:0xffebae);
        if(night) {
            int cut=(int)SDL_sqrtf(SDL_max(0,55-(j+2)*(j+2)));
            if(cut) pixels(s,sun+3-cut,19+j,cut*2,1,mix_rgb(0x282054,0x9f87ec,(19+j)/36.f));
        }
    }
    for(int i=0;i<23;i++) {
        int x=SDL_rand_r(&seed,SKY_W),y=12+SDL_rand_r(&seed,18);
        if(SDL_abs(x-sun)<14 && y<23) continue;
        int w=6+SDL_rand_r(&seed,21);
        pixels(s,x,y,w,1,night?0xaf9cf0:0xffad81);
        pixels(s,x+w/3,y-1,w/2,1,night?0x887ede:0xf58978);
    }
    for(int layer=0;layer<3;layer++) {
        Uint32 tones[2][3]={{0xc15a64,0x833958,0x512543},{0x7063bb,0x4a478f,0x34346a}};
        for(int x=0;x<SKY_W;x++) {
            int y=27+layer*6+(int)(4*SDL_sinf(x*.11f+layer)+2*SDL_sinf(x*.31f));
            y-=SDL_min(SDL_abs(sun-x)/6,10);
            y+=SDL_rand_r(&seed,3);
            pixels(s,x,y,1,SKY_H-y,tones[night][layer]);
            if(layer==2 && !SDL_rand_r(&seed,5)) spruce(s,x,y+1,4+SDL_rand_r(&seed,6),tones[night][layer]);
        }
    }
    for(int y=39;y<SKY_H;y++) {
        pixels(s,0,y,SKY_W,1,mix_rgb(night?0x665ac0:0xb04b63,night?0x272352:0x422143,(y-39)/17.f));
        int dx=SDL_rand_r(&seed,11)-5;
        pixels(s,sun-6+dx,y,5+SDL_rand_r(&seed,11),1,night?0x99dffa:0xffac74);
        for(int i=0;i<4;i++) {
            int x=SDL_rand_r(&seed,SKY_W);
            pixels(s,x,y,SDL_rand_r(&seed,10)+2,1,night?0x47438b:0x813653);
        }
    }
    if(night) {
        island(s,50,24,12);
        island(s,109,31,9);
    }
    for(int side=0;side<2;side++) {
        Uint32 color=night?0x191932:0x24132b;
        for(int x=0;x<66;x++) {
            int px=side?SKY_W-1-x:x;
            int y=35+x/3+SDL_rand_r(&seed,3);
            pixels(s,px,y,1,SKY_H-y,color);
            if(x%5==0) spruce(s,px,y+2,SDL_max(4,26-x/3+SDL_rand_r(&seed,11)),color);
        }
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(canvas,s);
    SDL_DestroySurface(s);
    if(texture) SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
    return texture;
}
static void scenery(bool night,SDL_FRect rect) {
    SDL_Texture **image=&scenes[night];
    if(!*image) *image=paint_scenery(night);
    if(*image) SDL_RenderTexture(canvas,*image,NULL,&rect);
}
