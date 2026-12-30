#include "../vendor/cJSON.h"
// Card IDs retain their Play picker index even when search hides earlier cards.
enum { INST_REDACTED, INST_CUSTOM, INST_MODPACK, INST_SEARCH, INST_NEW, INST_CARD };
static struct {
    TTF_Font *font;
    SDL_Texture *labels[INST_CARD],*result,*empty;
    SDL_FRect bounds[INST_CARD+SDL_arraysize(versions)];
    int tab,down;
    bool typing,dirty;
    char filter[120];
} instances;

static bool init_instances(SDL_Renderer *r)
{
    const char *names[]={"Redacted","Custom","Modpack","Search for instance","New instance"};
    char *file=NULL;
    if(SDL_asprintf(&file,"%sassets/Inter-Regular.ttf",SDL_GetBasePath())<0) return false;
    instances.font=TTF_OpenFont(file,36);
    SDL_free(file);
    if(!instances.font) return false;
    instances.down=-1;
    for(int i=0;i<INST_CARD;i++) {
        instances.labels[i]=label(r,instances.font,names[i]);
        if(!instances.labels[i]) return false;
    }
    instances.empty=label(r,instances.font,"No matching instances");
    return instances.empty!=NULL;
}

static void blur_instances(void)
{
    if(instances.typing) SDL_StopTextInput(window);
    instances.typing=false;
    instances.down=-1;
}

#include "instance_library.inc"

static void destroy_instances(void)
{
    clear_library();
    blur_instances();
    for(int i=0;i<INST_CARD;i++) SDL_DestroyTexture(instances.labels[i]);
    SDL_DestroyTexture(instances.result);
    SDL_DestroyTexture(instances.empty);
    if(instances.font) TTF_CloseFont(instances.font);
    SDL_zero(instances);
}

static int instance_hit(float x,float y)
{
    float d=SDL_GetWindowPixelDensity(window);
    SDL_FPoint p={x*d,y*d};
    for(int i=0;i<(int)SDL_arraysize(instances.bounds);i++)
        if(SDL_PointInRectFloat(&p,&instances.bounds[i])) return i;
    return -1;
}

bool instance_event(const SDL_Event *e)
{
    if((*instances.filter || instances.tab!=INST_REDACTED) && library_event(e)) return true;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) blur_instances();
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        if(e->button.button!=SDL_BUTTON_LEFT) return false;
        int id=instance_hit(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if(id!=INST_SEARCH) blur_instances();
            else if(!instances.typing) instances.typing=SDL_StartTextInput(window);
            instances.down=id;
            return id>=0;
        }
        int start=instances.down;
        instances.down=-1;
        if(start<0) return false;
        if(start==id) {
            if(id==INST_NEW) new_instance();
            if(id<INST_SEARCH) {
                instances.tab=id;
                instances.filter[0]=0;
                instances.dirty=true;
                library.first=0;
            }
            if(id>=INST_CARD && !*activity) select_version(id-INST_CARD);
        }
        return true;
    }
    if(!instances.typing) return false;
    size_t n=SDL_strlen(instances.filter);
    bool paste=e->type==SDL_EVENT_KEY_DOWN && e->key.key==SDLK_V && (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI));
    if(e->type==SDL_EVENT_TEXT_INPUT || paste) {
        char *clipboard=paste?SDL_GetClipboardText():NULL;
        const char *text=paste?clipboard:e->text.text;
        while(text && *text) {
            const char *start=text;
            Uint32 ch=SDL_StepUTF8(&text,NULL);
            size_t bytes=(size_t)(text-start);
            if(n+bytes>=sizeof instances.filter) break;
            if(ch<32 || ch==127) continue;
            SDL_memcpy(instances.filter+n,start,bytes);
            n+=bytes;
        }
        SDL_free(clipboard);
        instances.filter[n]=0;
        library.first=0;
        instances.dirty=true;
        return true;
    }
    if(e->type!=SDL_EVENT_KEY_DOWN) return false;
    if(e->key.key==SDLK_ESCAPE || e->key.key==SDLK_DELETE) {
        instances.filter[0]=0;
        instances.dirty=true;
        library.first=0;
        blur_instances();
    } else if(e->key.key==SDLK_BACKSPACE && n) {
        do { n--; } while(n && (instances.filter[n]&0xc0)==0x80);
        instances.filter[n]=0;
        library.first=0;
        instances.dirty=true;
    } else if(e->key.key==SDLK_RETURN) blur_instances();
    return true;
}

static void instance_box(SDL_Renderer *r,SDL_FRect b,float edge,bool active,bool hot)
{
    block(r,b.x,b.y+edge*2,b.w,b.h,0x08070d,170);
    block(r,b.x,b.y,b.w,b.h,active?0xff4550:hot?0xe4d7df:0x867780,active?255:190);
    block(r,b.x+edge,b.y+edge,b.w-2*edge,b.h-2*edge,active?0x381622:hot?0x302432:0x15121c,255);
}

void draw_instances(SDL_Renderer *r,SDL_Texture *logo,int width,int y,float u)
{
    float left=SDL_roundf(40*u),right=width-left,edge=SDL_max(1.f,SDL_roundf(1.5f*u));
    SDL_FRect *boxes=instances.bounds;
    SDL_zero(instances.bounds);
    boxes[INST_NEW]=(SDL_FRect){right-174*u,y+31*u,174*u,42*u};
    boxes[INST_SEARCH]=(SDL_FRect){right-255*u,y+112*u,255*u,40*u};
    float x=left;
    for(int i=0;i<INST_SEARCH;i++) {
        float w=instances.labels[i]->w*.5f*u;
        boxes[i]=(SDL_FRect){x,y+110*u,w,46*u};
        x+=w+36*u;
    }
    x=left;
    if(instances.tab==INST_REDACTED && !*instances.filter) for(int i=0;i<(int)SDL_arraysize(versions);i++) {
        boxes[INST_CARD+i]=(SDL_FRect){x,y+194*u,220*u,84*u};
        x+=238*u;
    }
    float mx,my;
    SDL_GetMouseState(&mx,&my);
    int hot=SDL_GetMouseFocus()==window?instance_hit(mx,my):-1;
    block(r,left,y+94*u,right-left,edge,0xf2e5ed,110);
    block(r,left,y+169*u,right-left,edge,0xf2e5ed,110);
    SDL_FRect b=boxes[INST_NEW];
    instance_box(r,b,edge,false,hot==INST_NEW);
    centered(r,instances.labels[INST_NEW],b.x+b.w/2,b.y+b.h/2,.5f*u);
    for(int i=0;i<INST_SEARCH;i++) {
        b=boxes[i];
        text_left(r,instances.labels[i],b.x,b.y+b.h/2,.5f*u,i!=instances.tab && i!=hot);
        if(i==instances.tab && !*instances.filter) block(r,b.x,y+166*u,b.w,4*u,0xff3544,255);
    }
    b=boxes[INST_SEARCH];
    instance_box(r,b,edge,instances.typing,hot==INST_SEARCH);
    if(instances.dirty) {
        SDL_DestroyTexture(instances.result);
        instances.result=*instances.filter?label(r,instances.font,instances.filter):NULL;
        instances.dirty=false;
    }
    SDL_Texture *text=instances.result?instances.result:instances.labels[INST_SEARCH];
    float scale=SDL_min(.46f*u,(b.w-32*u)/text->w);
    text_left(r,text,b.x+14*u,b.y+b.h/2,scale,!instances.result);
    if(instances.typing && SDL_GetTicks()%1000<550)
        block(r,b.x+12*u+(instances.result?text->w*scale+4*u:0),b.y+10*u,edge,20*u,0xffffff,255);
    if(*instances.filter || instances.tab!=INST_REDACTED) draw_library(r,left,y,u,edge);
    for(int i=0;i<(int)SDL_arraysize(versions);i++) {
        b=boxes[INST_CARD+i];
        if(!b.w) continue;
        bool active=!*prefs.instance_id && i==prefs.version_index;
        instance_box(r,b,edge,active,hot==INST_CARD+i);
        if(active) block(r,b.x,b.y+b.h-4*u,b.w,4*u,0xff3544,255);
        float cy=b.y+b.h/2;
        SDL_RenderTexture(r,logo,NULL,&(SDL_FRect){b.x+24*u,cy-23*u,46*u,46*u});
        text_left(r,numbers[i],b.x+88*u,cy,.7f*u,false);
    }
}
