// A single nearest-sampled panorama continues the clearing below its lower edge.
enum { CAVE_W=320, CAVE_H=160 };
static SDL_Texture *underground;
static int cave_theme=-1;

static void crystal(SDL_Surface *s,int x,int y,int height,int lean)
{
    int radius=SDL_max(2,height/6);
    for(int j=0;j<height;j++) {
        int tip=height-1-j;
        int w=SDL_min(radius,tip/2);
        int cx=x+lean*j/height;
        fill(s,cx-w,y-j,w*2+1,1,j<height/3?0x761b3b:0xef324f);
        fill(s,cx-w,y-j,w,1,j<height/3?0xc22c4c:0xff795a);
        if(tip<radius*2) fill(s,cx-w,y-j,w+1,1,0xffddb4);
        else if(j>height/4) fill(s,cx-w,y-j,1,1,0xffb68b);
        if(w>1) fill(s,cx+w,y-j,1,1,0x821334);
    }
}

static void cave_bridge(SDL_Surface *s)
{
    // A suspended timber walkway over the water, with a lantern at each end.
    for(int x=80;x<=239;x++) {
        float t=(x-80)/159.f;
        int y=101+(int)SDL_roundf(40*t*(1-t));
        fill(s,x,y,1,3,0x100b18);
        if(x%4) fill(s,x,y,1,1,0x79404a);
        if(!(x%12)) fill(s,x,y-8,1,12,0x130c17);
        fill(s,x,y-8,1,1,0x210f1b);
    }
    for(int side=0;side<2;side++) {
        int x=side?236:83;
        fill(s,x-1,84,3,21,0x1a0e19);
        fill(s,x-1,84,1,19,0x733444);
        x+=side?-5:5;
        fill(s,side?x-2:x-5,85,8,2,0x1a0c12);
        fill(s,x,87,1,4,0x1a0c12);
        fill(s,x-2,90,5,7,0x461728);
        fill(s,x-1,91,3,5,0xff6435);
        fill(s,x,91,1,4,0xffedb5);
    }
}

static SDL_Texture *make_underground(SDL_Renderer *r,int theme)
{
    SDL_Surface *s=SDL_CreateSurface(CAVE_W,CAVE_H,SDL_PIXELFORMAT_ARGB8888);
    if(!s) return NULL;
    Uint64 seed=71425;
    // The distant wall warms towards the waterline.
    for(int y=0;y<CAVE_H;y++) {
        int k=SDL_clamp((y-53)/4,0,20);
        fill(s,0,y,CAVE_W,1,0x160f22+k*0x030102);
    }
    for(int i=0;i<38;i++) {
        int x=SDL_rand_r(&seed,CAVE_W),w=3+SDL_rand_r(&seed,17);
        int bottom=60+SDL_rand_r(&seed,46);
        for(int y=45;y<bottom;y+=3) {
            int radius=1+(bottom-y)*w/44;
            fill(s,x-radius,y,2*radius,3,0x241629);
        }
    }
    for(int layer=0;layer<3;layer++) {
        Uint32 color=layer==0?0x361c32:layer==1?0x24152a:0x160f20;
        for(int x=0;x<CAVE_W;x+=3) {
            int y=100+layer*11+(int)(6*SDL_sinf(x*.071f+layer*3)+4*SDL_sinf(x*.14f));
            y-=SDL_rand_r(&seed,5);
            fill(s,x,y,3,60,color);
            if(!SDL_rand_r(&seed,9)) {
                int h=6+SDL_rand_r(&seed,24);
                for(int j=0;j<h;j+=3) {
                    int w=(h-j)/6;
                    fill(s,x-w,y-j,w*2+1,4,color);
                }
            }
        }
    }
    for(int y=128;y<CAVE_H;y++) {
        int k=(y-128)/3;
        fill(s,0,y,CAVE_W,1,0x47203a-k*0x050102);
        for(int i=0;i<9;i++) {
            int x=SDL_rand_r(&seed,CAVE_W);
            fill(s,x,y,2+SDL_rand_r(&seed,18),1,i%3?0x271329:0x69304a);
        }
    }
    cave_bridge(s);
    // Build the ceiling in uneven courses. A broken edge reveals the vault.
    for(int y=0;y<110;y+=6) {
        for(int x=-SDL_rand_r(&seed,13);x<CAVE_W;) {
            int w=7+SDL_rand_r(&seed,14);
            float edge=SDL_fabsf(x+w*.5f-160)/160;
            int roof=49+(int)(47*edge*edge*edge+6*SDL_sinf(x*.09f))+SDL_rand_r(&seed,6);
            if(y<roof) {
                bool dirt=y<19+SDL_rand_r(&seed,14);
                Uint32 body=dirt?0x442123:0x232030;
                int h=6+SDL_rand_r(&seed,4);
                int shade=SDL_rand_r(&seed,4);
                fill(s,x,y,w,h,dirt?0x351b22:0x110e1a);
                fill(s,x+1,y,w-1,h-1,body+shade*0x050303);
                if(dirt) {
                    fill(s,x+2,y+2,3,2,0x683328);
                    fill(s,x+w-4,y+4,2,2,0x301825);
                    fill(s,x+w/2,y+5,3,2,0x563028);
                } else fill(s,x+2,y+h-2,w-3,1,0x423349);
                fill(s,x+1,y+1,w/2,1,body);
                fill(s,x+w/2,y+2,2,2,body);
                if(y+6>=roof) {
                    int length=3+SDL_rand_r(&seed,18);
                    for(int j=0;j<length;j+=3) {
                        int width=(length-j)*w/length;
                        fill(s,x,y+5+j,width,3,0x1a1323);
                        fill(s,x+width-1,y+5+j,1,3,0x432239);
                    }
                }
            }
            x+=w;
        }
    }
    for(int i=0;i<26;i++) {
        int x=SDL_rand_r(&seed,CAVE_W),length=6+SDL_rand_r(&seed,32);
        for(int y=0;y<length;y+=3) {
            x+=SDL_rand_r(&seed,5)-2;
            fill(s,x,y,y<length/2?3:1,4,0x1c1019);
            if(y<length/2) fill(s,x+2,y,1,3,0x63302b);
            if(y==12) fill(s,x-4,y,5,2,0x24131a);
        }
    }
    // Rock shelves and crystals frame the bridge and leave open space in the middle.
    for(int side=0;side<2;side++) {
        for(int d=0;d<151;d+=4) {
            int x=side?CAVE_W-4-d:d;
            int y=d<82?82+d/4:131+(d-82)/2;
            y+=SDL_rand_r(&seed,5);
            fill(s,x,y,4,80,0x140e1b);
            fill(s,x,y,4,2,0x643045);
            for(int j=y+3;j<158;j+=6)
                fill(s,x,j,4,4+SDL_rand_r(&seed,3),SDL_rand_r(&seed,3)?0x211326:0x180f20);
        }
        for(int d=0;d<123;d+=4) {
            int x=side?CAVE_W-4-d:d;
            int y=116+d/3+SDL_rand_r(&seed,5);
            fill(s,x,y,4,50,0x0c0911);
            fill(s,x,y,4,1,0x5c2236);
        }
    }
    static const int clusters[][3]={{40,94,23},{269,97,30},{78,145,17},{232,148,19}};
    for(int i=0;i<SDL_arraysize(clusters);i++) {
        int x=clusters[i][0],y=clusters[i][1],h=clusters[i][2];
        crystal(s,x-6,y,h*2/3,-6);
        crystal(s,x,y,h,3);
        crystal(s,x+6,y,h/2,6);
        fill(s,x-11,y,22,3,0x1a0c18);
        fill(s,x-5,y-1,9,2,0x5f2834);
    }
    // Bake the light into the low-resolution texture once per accent.
    static const int lights[][3]={{40,86,32},{269,85,40},{78,138,27},{232,140,28},{88,93,22},{231,93,22},{160,114,52}};
    for(int y=0;y<CAVE_H;y++) {
        Uint32 *row=(Uint32 *)((Uint8 *)s->pixels+y*s->pitch);
        for(int x=0;x<CAVE_W;x++) {
            float glow=0;
            for(int i=0;i<SDL_arraysize(lights);i++) {
                int dx=x-lights[i][0],dy=y-lights[i][1],radius=lights[i][2];
                float f=SDL_max(0.f,1.f-SDL_sqrtf(dx*dx+dy*dy)/radius);
                glow+=f*f;
            }
            float brightness=SDL_min(1.f,.22f+y*.065f);
            brightness*=.65f+.35f*SDL_clamp(SDL_max((x-55)/40.f,(y-16)/20.f),0.f,1.f);
            int red=SDL_min(255,(int)(((row[x]>>16)&255)*brightness+135*glow));
            int green=SDL_min(255,(int)(((row[x]>>8)&255)*brightness+31*glow));
            int blue=SDL_min(255,(int)((row[x]&255)*brightness+18*glow));
            Uint32 rgb=tint((red<<16)|(green<<8)|blue,theme);
            if(theme==8) rgb=((red*5+green*3+blue*2)/10)*0x010101;
            row[x]=0xff000000u|rgb;
        }
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(r,s);
    SDL_DestroySurface(s);
    if(texture) SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
    return texture;
}

void draw_underground(SDL_Renderer *r,int width,int y,int height,int theme)
{
    if(!underground || cave_theme!=theme) {
        SDL_DestroyTexture(underground);
        underground=make_underground(r,theme);
        cave_theme=theme;
    }
    SDL_FRect bounds={0,y,width,height};
    if(underground) SDL_RenderTexture(r,underground,NULL,&bounds);
    else {
        SDL_SetRenderDrawColor(r,12,9,17,255);
        SDL_RenderFillRect(r,&bounds);
    }
}
