#include "model.h"
#include <math.h>

typedef struct { float x,y,z; } Point;
typedef struct { float x; int y,w,h,d,u,v; bool mirror; } Part;
typedef struct {
    SDL_Vertex vertices[72*4];
    int indices[72*6], faces;
    float x,y,scale,sn,cs,time,atlas_height;
    float yaw_s,yaw_c,pitch_s,pitch_c;
} Mesh;
// Keep the Wardrobe turn separate from the shared manual rotation.
static float angle=-.43f;
static bool dragging;
static SDL_FRect area;
static struct {
    float offset, start, distance, started;
    bool active;
} turn;

void model_turn_to(bool back)
{
    float target=back?SDL_PI_F:0;
    turn.start=turn.offset;
    turn.distance=remainderf(target-angle-turn.offset,2*SDL_PI_F);
    turn.started=-1;
    turn.active=true;
    dragging=false;
}

void model_clear_turn(void)
{
    SDL_zero(turn);
}

static float model_rotation(float time)
{
    if(turn.active) {
        if(turn.started<0) turn.started=time;
        float progress=SDL_clamp((time-turn.started)/.45f,0.f,1.f);
        float eased=progress*progress*(3-2*progress);
        turn.offset=turn.start+turn.distance*eased;
        turn.active=progress<1;
    }
    return angle+turn.offset;
}

void model_event(const SDL_Event *e)
{
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) dragging=false;
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT) {
        SDL_FPoint p={e->button.x,e->button.y};
        dragging=SDL_PointInRectFloat(&p,&area);
        if(dragging) turn.active=false;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && dragging && e->button.button==SDL_BUTTON_LEFT) {
        dragging=false;
    }
    if(e->type==SDL_EVENT_MOUSE_MOTION && dragging)
        angle+=e->motion.xrel*SDL_PI_F/area.w;
    if(e->type==SDL_EVENT_KEY_DOWN && (e->key.key==SDLK_LEFT || e->key.key==SDLK_RIGHT)) {
        turn.active=false;
        angle+=(e->key.key==SDLK_LEFT?-1:1)*SDL_PI_F/12;
    }
}

static Point project(const Mesh *m,Part p,float x,float y,float z)
{
    float t=m->time,phase=1.55f*t;
    if(p.mirror) x=-x;
    if(!p.y) {
        // Rotate both skin layers around the same point inside the head.
        float depth=z*m->pitch_c-(y-4)*m->pitch_s;
        y=4+(y-4)*m->pitch_c+z*m->pitch_s;
        z=depth*m->yaw_c-x*m->yaw_s;
        x=x*m->yaw_c+depth*m->yaw_s;
    } else if(p.y==8 && p.x) {
        float sign=p.x<0?-1:1;
        float tilt=sign*(.075f+.016f*SDL_sinf(phase));
        float swing=sign*.034f*SDL_sinf(phase+.65f);
        float down=(y-2)*SDL_cosf(tilt)-x*SDL_sinf(tilt);
        x=x*SDL_cosf(tilt)+(y-2)*SDL_sinf(tilt);
        y=2+down*SDL_cosf(swing)-z*SDL_sinf(swing);
        z=down*SDL_sinf(swing)+z*SDL_cosf(swing);
    }
    x+=p.x;
    y+=p.y;
    y-=.13f*SDL_sinf(phase)*SDL_clamp((20-y)/12,0.f,1.f);
    float depth=z*m->cs-x*m->sn;
    return (Point){m->x+m->scale*(x*m->cs+z*m->sn),m->y+m->scale*(y+.14f*depth),depth};
}

// Orthographic projection keeps UV interpolation affine. Cull back faces by winding.
static void face(Mesh *m,Point corners[8],int a,int b,int c,int d,
                 int u,int v,int w,int h,float light,bool mirror)
{
    Point p=corners[a],q=corners[b],r=corners[d];
    float cross=(q.x-p.x)*(r.y-p.y)-(q.y-p.y)*(r.x-p.x);
    if((mirror?-cross:cross)<=0) return;
    int ids[]={a,b,c,d},base=m->faces*4;
    for(int k=0;k<4;k++) {
        Point pt=corners[ids[k]];
        float tx=(u+((k==1||k==2)?w:0))/64.f;
        float ty=(v+(k>=2?h:0))/m->atlas_height;
        m->vertices[base+k]=(SDL_Vertex){{pt.x,pt.y},{light,light,light,1},{tx,ty}};
    }
    int tri[]={base,base+1,base+2,base,base+2,base+3};
    SDL_memcpy(m->indices+6*m->faces,tri,sizeof tri);
    m->faces++;
}

static void box(Mesh *m,Part p,float pad)
{
    Point corners[8];
    for(int i=0;i<8;i++)
        corners[i]=project(m,p,(i&1?1:-1)*(.5f*p.w+pad),i&2?p.h+pad:-pad,(i&4?1:-1)*(.5f*p.d+pad));
    int u=p.u,v=p.v,w=p.w,h=p.h,d=p.d;
    face(m,corners,0,1,5,4,u+d,v,w,d,1,p.mirror);
    face(m,corners,4,5,7,6,u+d,v+d,w,h,.96f,p.mirror);
    face(m,corners,1,0,2,3,u+2*d+w,v+d,w,h,.94f,p.mirror);
    face(m,corners,0,4,6,2,u,v+d,d,h,.73f,p.mirror);
    face(m,corners,5,1,3,7,u+d+w,v+d,d,h,.74f,p.mirror);
    face(m,corners,6,7,3,2,u+d+w,v,w,d,.65f,p.mirror);
}

static void part(Mesh *m,Part p,int outer_u,int outer_v,bool overlay)
{
    box(m,p,0);
    if(!overlay) return;
    p.u=outer_u;
    p.v=outer_v;
    box(m,p,p.y==0?.55f:.32f);
}

float model_scale(int w,int h)
{
    return SDL_min(h*.64f/32,w*.42f/22);
}

static void head_pose(Mesh *m,SDL_Window *window,SDL_Rect viewport,float density,bool follow)
{
    static float yaw,pitch,last;
    float idle=.10f+.045f*SDL_sinf(.73f*m->time)+.018f*SDL_sinf(1.21f*m->time);
    float target=idle,tilt=0;
    if(follow && !dragging && SDL_GetMouseFocus()==window && SDL_GetKeyboardFocus()==window) {
        float x,y;
        SDL_GetMouseState(&x,&y);
        float dx=(x*density-viewport.x-m->x)/m->scale;
        float dy=(y*density-viewport.y-m->y)/m->scale-4;
        // Ease out when rotated away so the neck never twists behind the body.
        float weight=SDL_clamp(m->cs*1.6f,0.f,1.f);
        float turn=SDL_atan2f(dx,38)-SDL_atan2f(m->sn,m->cs);
        target+=weight*(SDL_clamp(turn,-.78f,.78f)-idle);
        tilt=weight*SDL_clamp(SDL_atan2f(dy,56),-.24f,.32f);
    }
    float ease=1-SDL_expf(-11*SDL_clamp(m->time-last,0.f,.1f));
    if(!follow || !last) ease=1;
    last=m->time;
    yaw+=(target-yaw)*ease;
    pitch+=(tilt-pitch)*ease;
    m->yaw_s=SDL_sinf(yaw); m->yaw_c=SDL_cosf(yaw);
    m->pitch_s=SDL_sinf(pitch); m->pitch_c=SDL_cosf(pitch);
}

static void draw_body(SDL_Renderer *r,SDL_Texture *skin,bool slim,bool layers,Mesh *m);

void draw_thumbnail(SDL_Renderer *r,SDL_Texture *skin,bool slim,bool layers,SDL_FRect box)
{
    float s=SDL_min(box.w/20,box.h/34);
    Mesh m={.atlas_height=skin->h,.x=box.x+box.w/2,.y=box.y+box.h/2-16*s,.scale=s,
        .sn=-.34f,.cs=.9404255f,.yaw_c=1,.pitch_c=1};
    draw_body(r,skin,slim,layers,&m);
}

float draw_model(SDL_Renderer *r,SDL_Texture *skin,bool slim,bool layers,float center,int w,int h,float t,bool follow)
{
    return draw_model_with_cape(r,skin,NULL,slim,layers,center,w,h,t,follow);
}

static void draw_cape(SDL_Renderer *r,SDL_Texture *cape,Mesh *model)
{
    Mesh mesh=*model;
    mesh.atlas_height=32;
    mesh.faces=0;
    Point corners[8];
    float tilt=.19f+.025f*SDL_sinf(mesh.time*1.55f);
    Part cape_part={0,8,10,16,1,0,0,false};
    for(int i=0;i<8;i++) {
        float y=i&2?16.f:0.f;
        float z=i&4?-2.4f:-3.4f;
        corners[i]=project(&mesh,cape_part,i&1?5.f:-5.f,y*SDL_cosf(tilt),z-y*SDL_sinf(tilt));
    }
    // The negative Z face points away from the player's back.
    face(&mesh,corners,1,0,2,3,CAPE_OUTER_U,1,10,16,1,false);
    face(&mesh,corners,4,5,7,6,CAPE_INNER_U,1,10,16,.91f,false);
    face(&mesh,corners,0,4,6,2,11,1,1,16,.75f,false);
    face(&mesh,corners,5,1,3,7,0,1,1,16,.75f,false);
    SDL_RenderGeometry(r,cape,mesh.vertices,4*mesh.faces,mesh.indices,6*mesh.faces);
}

float draw_model_with_cape(SDL_Renderer *r,SDL_Texture *skin,SDL_Texture *cape,bool slim,
    bool layers,float center,int w,int h,float t,bool follow)
{
    float s=model_scale(w,h);
    float rotation=model_rotation(t);
    Mesh m={.atlas_height=skin->h,.x=center,.y=h*.5f-16*s,.scale=s,.sn=SDL_sinf(rotation),.cs=SDL_cosf(rotation),.time=t};
    SDL_Rect viewport;
    SDL_GetRenderViewport(r,&viewport);
    float density=SDL_GetWindowPixelDensity(SDL_GetRenderWindow(r));
    head_pose(&m,SDL_GetRenderWindow(r),viewport,density,follow);
    area=(SDL_FRect){(center-10*s)/density,(viewport.y+m.y-s)/density,20*s/density,34*s/density};
    if(cape && m.cs>=0) draw_cape(r,cape,&m);
    draw_body(r,skin,slim,layers,&m);
    if(cape && m.cs<0) draw_cape(r,cape,&m);
    return m.y;
}

static void draw_body(SDL_Renderer *r,SDL_Texture *skin,bool slim,bool layers,Mesh *m)
{
    // Draw the far limbs first, then the torso and near arm. The head covers the shoulders.
    bool modern=skin->h==64;
    int arm=modern && slim?3:4;
    float offset=4+arm*.5f;
    Part legs[]={{-2,20,4,12,4,0,16,false},{2,20,4,12,4,modern?16:0,modern?48:16,!modern}};
    Part arms[]={{-offset,8,arm,12,4,40,16,false},{offset,8,arm,12,4,modern?32:40,modern?48:16,!modern}};
    int far=m->sn>0;
    for(int i=0;i<2;i++) {
        int side=far^i;
        part(m,legs[side],0,side?48:32,modern);
    }
    part(m,arms[far],far?48:40,far?48:32,modern);
    part(m,(Part){0,8,8,12,4,16,16,false},16,32,modern);
    part(m,arms[1-far],far?40:48,far?32:48,modern);
    part(m,(Part){0,0,8,8,8,0,0,false},32,0,layers);
    SDL_RenderGeometry(r,skin,m->vertices,4*m->faces,m->indices,6*m->faces);
}
