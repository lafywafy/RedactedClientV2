#include "play.h"
#include "settings.h"
#include "clearing.h"
#include "game.h"
#include <SDL3_ttf/SDL_ttf.h>
#include "../vendor/clay.h"

enum { PICKER_ROWS=6 };
enum { OUTSIDE, PLAY_FACE, SWITCH, SIGN, JOIN_PANEL, JOIN_BUTTON, FORGET_BUTTON, PANEL, FIRST_ROW };
static SDL_Texture *play_text,*numbers[2];
static SDL_FRect hits[FIRST_ROW+PICKER_ROWS];
static SDL_Window *window;
static TTF_Font *search_font;
static SDL_Texture *titles[2],*subtitle,*hint,*empty,*query_text;
static char query[120];
static bool opened,query_dirty;
static int cursor;
static int *visible,matches,pinned,picker_offset,row_count=2;
static int pressed;
static bool focused,cancellable;
static PlayRequest requested;
static char activity[64];
static int percent;
static SDL_Texture *activity_text,*cancel_text;

PlayRequest take_play_request(void)
{
    PlayRequest result=requested;
    requested=PLAY_NONE;
    return result;
}

static char instance_game[32],instance_name[120];
static SDL_Texture *instance_label;
const char *selected_version(void) { return *prefs.instance_id?instance_game:versions[prefs.version_index]; }

void select_version(int index)
{
    if(index==prefs.version_index && !*prefs.instance_id) return;
    prefs.instance_id[0]=0;
    SDL_DestroyTexture(instance_label);
    instance_label=NULL;
    prefs.version_index=index;
    save_settings(&prefs);
}

static SDL_Texture *label(SDL_Renderer *r,TTF_Font *font,const char *text)
{
    SDL_Surface *surface=TTF_RenderText_Blended(font,text,0,(SDL_Color){255,251,245,255});
    if(!surface) return NULL;
    SDL_Texture *texture=SDL_CreateTextureFromSurface(r,surface);
    SDL_DestroySurface(surface);
    return texture;
}

bool can_select_version(void) { return !*activity; }
void select_local_instance(const char *dir,const char *game,const char *name) {
    SDL_strlcpy(prefs.instance_id,dir,sizeof prefs.instance_id);
    SDL_strlcpy(instance_game,game,sizeof instance_game);
    SDL_strlcpy(instance_name,name,sizeof instance_name);
    SDL_DestroyTexture(instance_label);
    instance_label=NULL;
}

bool init_play(SDL_Renderer *r)
{
    char *file=NULL;
    if(SDL_asprintf(&file,"%sassets/Inter-Bold.ttf",SDL_GetBasePath())<0) return false;
    TTF_Font *font=TTF_OpenFont(file,52);
    SDL_free(file);
    if(!font) return false;
    play_text=label(r,font,"PLAY");
    TTF_SetFontSize(font,40);
    for(int i=0;i<2;i++) numbers[i]=label(r,font,versions[i]);
    window=SDL_GetRenderWindow(r);
    TTF_SetFontSize(font,32);
    titles[0]=label(r,font,"Minecraft 1.8");
    titles[1]=label(r,font,"Minecraft 26.4");
    TTF_CloseFont(font);
    if(SDL_asprintf(&file,"%sassets/Inter-Medium.ttf",SDL_GetBasePath())<0) return false;
    search_font=TTF_OpenFont(file,28);
    SDL_free(file);
    if(!search_font) return false;
    cancel_text=label(r,search_font,"Cancel");
    subtitle=label(r,search_font,"Redacted Client");
    hint=label(r,search_font,"Search versions or instances...");
    empty=label(r,search_font,"No matching instances");
    return play_text && numbers[0] && numbers[1] && titles[0] && titles[1] && subtitle && hint && empty && cancel_text;
}

static bool editing,replace_address;
static char address[sizeof ((Installation *)0)->server];
static const char *join_error;
#include "servers.inc"
enum { SLOT=FIRST_ROW+PICKER_ROWS, ADD=SLOT+PAGE_SIZE, PREVIOUS, NEXT_PAGE };
static SDL_FRect cells[PAGE_SIZE+3];

static void change_page(int delta)
{
    int page=SDL_clamp(servers.page+delta,0,SDL_max(0,servers.count-1)/PAGE_SIZE);
    if(page!=servers.page) {
        clear_icons();
        servers.page=page;
        pressed=OUTSIDE;
    }
}
enum { JOIN_TITLE, JOIN_FIELD, JOIN_HINT, JOIN_LABEL, FORGET_LABEL, SIGN_HINT, PICKER_NAME, PICKER_INFO=PICKER_NAME+PICKER_ROWS, JOIN_TEXT_COUNT=PICKER_INFO+PICKER_ROWS };
static struct { char text[320]; SDL_Texture *texture; } cached_text[JOIN_TEXT_COUNT];

void destroy_play(void)
{
    SDL_DestroyTexture(instance_label);
    instance_label=NULL;
    SDL_free(visible);
    visible=NULL;
    stop_icons();
    free_servers();
    if(opened || editing) SDL_StopTextInput(window);
    for(int i=0;i<JOIN_TEXT_COUNT;i++) SDL_DestroyTexture(cached_text[i].texture);
    SDL_DestroyTexture(activity_text);
    SDL_DestroyTexture(cancel_text);
    if(search_font) TTF_CloseFont(search_font);
    SDL_DestroyTexture(query_text);
    SDL_DestroyTexture(empty);
    SDL_DestroyTexture(hint);
    SDL_DestroyTexture(subtitle);
    for(int i=0;i<2;i++) SDL_DestroyTexture(titles[i]);
    SDL_DestroyTexture(play_text);
    for(int i=0;i<2;i++) SDL_DestroyTexture(numbers[i]);
}

// This row shares the header's Clay layout and display scale.
void layout_play(float scene_height)
{
    float h=SDL_min(scene_height*.14f,SDL_clamp(scene_height*.105f,46.f,74.f));
    uint16_t margin=(uint16_t)SDL_roundf(scene_height*.125f-h*.5f);
    CLAY({.layout={.sizing={CLAY_SIZING_GROW(),CLAY_SIZING_GROW()},
                   .padding={.bottom=margin},.childAlignment={CLAY_ALIGN_X_CENTER,CLAY_ALIGN_Y_BOTTOM}}}) {
        CLAY({.id=CLAY_ID("Play"),.layout={.sizing={CLAY_SIZING_FIXED(3.2f*h),CLAY_SIZING_FIXED(h)}}}) {}
        CLAY({.id=CLAY_ID("Version"),.layout={.sizing={CLAY_SIZING_FIXED(1.95f*h),CLAY_SIZING_FIXED(h)}}}) {}
    }
}

// Only the matching local instances scroll below the built-in releases.
static int picker_index(int row)
{
    return row<pinned?row:row+picker_offset;
}

static int hit(float x,float y)
{
    SDL_FPoint point={x,y};
    if(editing) {
        for(int i=FORGET_BUTTON;i>=JOIN_PANEL;i--)
            if(SDL_PointInRectFloat(&point,&hits[i])) return i;
        return OUTSIDE;
    }
    if(opened && SDL_PointInRectFloat(&point,&hits[PANEL])) {
        for(int i=0;i<row_count && picker_index(i)<matches;i++)
            if(SDL_PointInRectFloat(&point,&hits[FIRST_ROW+i])) return FIRST_ROW+i;
        return PANEL;
    }
    if(SDL_PointInRectFloat(&point,&hits[SWITCH])) return SWITCH;
    if(SDL_PointInRectFloat(&point,&hits[PLAY_FACE])) return PLAY_FACE;
    SDL_FRect board=sign_bounds();
    if(!opened && !*activity && SDL_PointInRectFloat(&point,&board)) {
        for(int i=0;i<PAGE_SIZE+3;i++)
            if(SDL_PointInRectFloat(&point,&cells[i])) return SLOT+i;
        return SIGN;
    }
    return OUTSIDE;
}

static void reveal_cursor(void)
{
    if(cursor>=pinned && row_count>pinned)
        picker_offset=SDL_clamp(picker_offset,cursor-row_count+1,cursor-pinned);
    picker_offset=SDL_clamp(picker_offset,0,SDL_max(0,matches-row_count));
}

static bool selected_row(int id)
{
    if(id<2) return !*prefs.instance_id && id==prefs.version_index;
    const LocalInstance *entry=local_instance(id-2);
    return entry && !SDL_strcmp(entry->dir,prefs.instance_id);
}

static void filter_versions(void)
{
    cursor=picker_offset=pinned=matches=0;
    pressed=OUTSIDE;
    query_dirty=true;
    int count=local_instance_count();
    int *rows=SDL_realloc(visible,(count+2)*sizeof *rows);
    if(!rows) return;
    visible=rows;
    for(int i=0;i<2;i++) {
        char title[64];
        SDL_snprintf(title,sizeof title,"Minecraft %s Redacted Client",versions[i]);
        if(!query[0] || SDL_strcasestr(title,query)) visible[matches++]=i;
    }
    pinned=matches;
    for(int pack=0;pack<=1;pack++) for(int i=0;i<count;i++) {
        const LocalInstance *entry=local_instance(i);
        if(entry->pack!=pack) continue;
        if(!*query || SDL_strcasestr(entry->name,query) || SDL_strcasestr(entry->description,query))
            visible[matches++]=i+2;
    }
    if(!*query) for(int i=0;i<matches;i++)
        if(selected_row(visible[i])) { cursor=i; break; }
    reveal_cursor();
}

static void choose_match(int index)
{
    if(index<0 || index>=matches || !can_select_version()) return;
    int id=visible[index];
    if(id<2) select_version(id);
    else {
        const LocalInstance *entry=local_instance(id-2);
        if(!entry) return;
        select_local_instance(entry->dir,entry->game,entry->name);
        save_settings(&prefs);
    }
}

static void menu(bool show)
{
    opened=show;
    if(show) {
        query[0]=0;
        filter_versions();
        SDL_StartTextInput(window);
    } else SDL_StopTextInput(window);
}

static void edit_join(bool show)
{
    editing=show;
    focused=false;
    pressed=OUTSIDE;
    join_error=NULL;
    if(show) {
        SDL_strlcpy(address,editing_row<0?"":servers.rows[editing_row].host,sizeof address);
        replace_address=*address!=0;
        SDL_StartTextInput(window);
    } else { editing_row=-1; SDL_StopTextInput(window); }
}

static void submit_join(bool forget)
{
    if(!forget && !valid_server_address(address)) {
        join_error="Enter a server name or IP and optional port";
        return;
    }
    if(!forget && editing_row>=0 && !SDL_strcmp(address,servers.rows[editing_row].host)) {
        edit_join(false);
        return;
    }
    join_error=save_server(forget);
    if(!join_error) {
        edit_join(false);
        refresh_servers();
    }
}

static void type_address(const char *text)
{
    if(!text) return;
    size_t n=replace_address?0:SDL_strlen(address);
    if(SDL_strlen(text)>=sizeof address-n) {
        join_error="Address too long";
        return;
    }
    for(const char *p=text;*p;p++) if((unsigned char)*p<=32 || (unsigned char)*p>126) {
        join_error="Use a server name or IP without spaces";
        return;
    }
    SDL_strlcpy(address+n,text,sizeof address-n);
    replace_address=false;
    join_error=NULL;
}

static bool join_event(const SDL_Event *e)
{
    if(e->type==SDL_EVENT_TEXT_INPUT) {
        type_address(e->text.text);
        return true;
    }
    if(e->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode key=e->key.key;
        bool ctrl=(e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))!=0;
        if(key==SDLK_ESCAPE) edit_join(false);
        else if((key==SDLK_RETURN || key==SDLK_KP_ENTER) && !e->key.repeat) submit_join(false);
        else if(ctrl && key==SDLK_A) replace_address=true;
        else if(ctrl && key==SDLK_V && !e->key.repeat) {
            char *text=SDL_GetClipboardText();
            type_address(text);
            SDL_free(text);
        } else if(key==SDLK_BACKSPACE || key==SDLK_DELETE) {
            if(*address) address[replace_address?0:SDL_strlen(address)-1]=0;
            replace_address=false;
            join_error=NULL;
        } else if(key==SDLK_END || key==SDLK_RIGHT) replace_address=false;
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        int target=hit(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if(target==OUTSIDE) edit_join(false);
            else if(e->button.button==SDL_BUTTON_LEFT) {
                pressed=target;
                replace_address=false;
            }
        } else if(e->button.button==SDL_BUTTON_LEFT) {
            if(pressed==target && (target==JOIN_BUTTON || target==FORGET_BUTTON))
                submit_join(target==FORGET_BUTTON);
            pressed=OUTSIDE;
        }
        return true;
    }
    return false;
}

void play_status(const char *text,int progress,bool cancel)
{
    if(*text && editing) edit_join(false);
    if(*text && opened) menu(false);
    if(*text) focused=false;
    cancellable=cancel;
    percent=progress;
    if(SDL_strcmp(activity,text)) {
        SDL_strlcpy(activity,text,sizeof activity);
        SDL_DestroyTexture(activity_text);
        activity_text=*text?label(SDL_GetRenderer(window),search_font,text):NULL;
    }
}

void dismiss_play_controls(void)
{
    blur_instances();
    pressed=OUTSIDE;
    focused=false;
    if(opened) menu(false);
    if(editing) edit_join(false);
}

bool play_popup_open(void) { return opened || editing; }

bool play_event(const SDL_Event *e)
{
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) dismiss_play_controls();
    if(editing) return join_event(e);
    if(!opened && !*activity && e->type==SDL_EVENT_KEY_DOWN && !e->key.repeat &&
       e->key.key==SDLK_J && (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))) {
        edit_join(true);
        return true;
    }
    if(opened && e->type==SDL_EVENT_MOUSE_WHEEL && e->wheel.y) {
        float delta=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
        picker_offset=SDL_clamp(picker_offset+(delta<0?1:-1),0,SDL_max(0,matches-row_count));
        if(cursor>=pinned && matches>row_count)
            cursor=SDL_clamp(cursor,picker_offset+pinned,picker_offset+row_count-1);
        pressed=OUTSIDE;
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_WHEEL && servers.count>PAGE_SIZE && !opened && !*activity) {
        SDL_FRect board=sign_bounds();
        SDL_FPoint point={e->wheel.mouse_x,e->wheel.mouse_y};
        if(SDL_PointInRectFloat(&point,&board) && e->wheel.y) {
            int before=servers.page;
            float delta=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
            change_page(delta>0?-1:1);
            return before!=servers.page;
        }
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_RIGHT) {
        int target=hit(e->button.x,e->button.y);
        int row=servers.page*PAGE_SIZE+target-SLOT;
        if(target>=SLOT && target<ADD && row<servers.count) {
            editing_row=row;
            edit_join(true);
            return true;
        }
    }
    if(opened && e->type==SDL_EVENT_TEXT_INPUT) {
        size_t n=SDL_strlen(query);
        SDL_utf8strlcpy(query+n,e->text.text,sizeof query-n);
        filter_versions();
        return true;
    }
    if(e->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode key=e->key.key;
        if(opened) {
            if(key==SDLK_ESCAPE || key==SDLK_TAB) menu(false);
            else if(key==SDLK_BACKSPACE && query[0]) {
                size_t n=SDL_strlen(query);
                do { n--; } while(n && (query[n]&0xc0)==0x80);
                query[n]=0;
                filter_versions();
            } else if((key==SDLK_DOWN || key==SDLK_UP) && matches) {
                cursor=(cursor+(key==SDLK_DOWN?1:matches-1))%matches;
                reveal_cursor();
            } else if(key==SDLK_RETURN && matches && !e->key.repeat) {
                choose_match(cursor);
                menu(false);
            }
            return true;
        }
        if(*activity) {
            if(key==SDLK_ESCAPE && cancellable && !e->key.repeat) requested=PLAY_STANDARD;
            return false;
        }
        if(!focused && key==SDLK_RETURN && !e->key.repeat) {
            requested=PLAY_STANDARD;
            return true;
        }
        if(key==SDLK_TAB) {
            if(!e->key.repeat) focused=!focused;
            return true;
        }
        if(focused && key==SDLK_ESCAPE) focused=false;
        if(focused && (key==SDLK_DOWN || key==SDLK_RETURN || key==SDLK_SPACE)) {
            if(!e->key.repeat) menu(true);
            return true;
        }
    }
    if((e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) &&
       e->button.button==SDL_BUTTON_LEFT) {
        int target=hit(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            focused=false;
            if(opened && target==OUTSIDE) menu(false);
            pressed=target;
            return pressed!=OUTSIDE;
        }
        int start=pressed;
        pressed=OUTSIDE;
        if(start==target) {
            if(*activity) {
                if(target==SWITCH && cancellable) requested=PLAY_STANDARD;
            } else if(target==ADD) {
                edit_join(true);
            } else if(target==PREVIOUS || target==NEXT_PAGE) {
                change_page(target==PREVIOUS?-1:1);
            } else if(target>=SLOT && target<ADD) {
                int row=servers.page*PAGE_SIZE+target-SLOT;
                if(row<servers.count) {
                    SDL_strlcpy(join_host,servers.rows[row].host,sizeof join_host);
                    if(valid_server_address(join_host)) requested=PLAY_JOIN;
                    else { editing_row=row; edit_join(true); }
                }
            } else if(target==SIGN) {
                return true;
            } else if(target==SWITCH) menu(!opened);
            else if(target>=FIRST_ROW) {
                choose_match(picker_index(target-FIRST_ROW));
                menu(false);
            } else if(target==PLAY_FACE) {
                if(opened) menu(false);
                else requested=PLAY_STANDARD;
            }
        }
        return start!=OUTSIDE;
    }
    return false;
}
static void block(SDL_Renderer *r,float x,float y,float w,float h,Uint32 rgb,Uint8 alpha)
{
    rgb=tint(rgb,prefs.accent);
    SDL_SetRenderDrawColor(r,rgb>>16,rgb>>8,rgb,alpha);
    SDL_FRect rect={x,y,w,h};
    SDL_RenderFillRect(r,&rect);
}

static float mix(float a,float b,float t) { return a+(b-a)*t; }

// Stepped outer corners, square inner seam and a narrow bottom bevel.
static void segment(SDL_Renderer *r,SDL_FRect b,int side,bool hot,bool down,float px)
{
    bool play=side==PLAY_FACE;
    float x=b.x,y=b.y,w=b.w,h=b.h;
    Uint32 rim=play?0xff7770:0xb83c45;
    Uint32 top=play?(hot?0xff6253:0xff4847):(hot?0x8e303e:0x5c1a28);
    Uint32 bottom=play?(hot?0xec2438:0xce142b):(hot?0x5b1424:0x310d19);
    top=tint(top,prefs.accent); bottom=tint(bottom,prefs.accent);
    float step=px*2;
    float lip=(down?1:3)*px;
    float lift=down?2*px:0;
    y+=lift;
    h-=lift;
    // Horizontal strips keep the staircase silhouette aligned to whole pixels.
    float stops[]={0,step,2*step,h-2*step,h-step,h};
    for(int k=0;k<5;k++) {
        float inset=step*SDL_abs(2-k);
        float left=x+(play?inset:0),right=x+w-(play?0:inset);
        float a=y+stops[k],z=y+stops[k+1];
        block(r,left,a,right-left,z-a,play?0x800e23:0x290711,255);
        z=SDL_min(z,y+h-lip);
        if(z<=a) continue;
        SDL_Vertex v[4]={0};
        for(int i=0;i<4;i++) {
            float yy=i<2?a:z;
            float t=(yy-y)/(h-lip);
            v[i].position=(SDL_FPoint){i%2?right:left,yy};
            v[i].color=(SDL_FColor){
                mix((top>>16)/255.f,(bottom>>16)/255.f,t),
                mix(((top>>8)&255)/255.f,((bottom>>8)&255)/255.f,t),
                mix((top&255)/255.f,(bottom&255)/255.f,t),1};
        }
        const int indices[]={0,1,2,2,1,3};
        SDL_RenderGeometry(r,NULL,v,4,indices,6);
        block(r,play?left:right-px,a,px,z-a,rim,200);
    }
    block(r,x+(play?2*step:0),y,w-2*step,px,rim,255);
    if(!play) block(r,x,y,px,h-lip,0xff8583,95);
}

static void centered(SDL_Renderer *r,SDL_Texture *text,float x,float y,float scale)
{
    float w=SDL_roundf(text->w*scale),h=SDL_roundf(text->h*scale);
    SDL_FRect dst={SDL_roundf(x-w/2),SDL_roundf(y-h/2),w,h};
    SDL_RenderTexture(r,text,NULL,&dst);
}

static void text_left(SDL_Renderer *r,SDL_Texture *t,float x,float y,float s,bool muted)
{
    SDL_SetTextureColorMod(t,muted?175:255,muted?172:255,muted?185:255);
    centered(r,t,x+t->w*s*.5f,y,s);
}

static SDL_Texture *cached_label(SDL_Renderer *r,int id,const char *text);

static void draw_menu(SDL_Renderer *r,SDL_Texture *logo,float x,float end,float y,float h,float density)
{
    float s=SDL_max(.82f,h/64);
    // Reserve room for the header, pinned releases and at least one local row.
    int minimum=pinned==2 && matches>2?3:2;
    if(minimum==3) s=SDL_min(s,y/(145+62*minimum));
    float w=SDL_roundf(356*s);
    int capacity=SDL_clamp((int)((y/s-145)/62),minimum,PICKER_ROWS);
    row_count=SDL_clamp(matches,2,capacity);
    reveal_cursor();
    float height=(73+62*row_count)*s;
    float left=SDL_roundf((x+end-w)/2),top=SDL_roundf(y-height-10*s);
    hits[PANEL]=(SDL_FRect){left/density,top/density,w/density,height/density};
    block(r,left-3*s,top+3*s,w+6*s,height+4*s,0x080409,175);
    block(r,left-2*s,top-2*s,w+4*s,height+4*s,0x080609,255);
    block(r,left,top,w,height,0x47343e,255);
    block(r,left+s,top+s,w-2*s,height-2*s,0x19171e,255);
    block(r,left+12*s,top+12*s,w-24*s,36*s,0x57414d,255);
    block(r,left+13*s,top+13*s,w-26*s,34*s,0x0d0c12,255);
    float lens=left+30*s;
    for(int i=0;i<24;i++) {
        float a=i*SDL_PI_F/12;
        block(r,SDL_roundf(lens+5*s*SDL_cosf(a)),SDL_roundf(top+28*s+5*s*SDL_sinf(a)),2*s,2*s,0xaba5b3,255);
    }
    for(int i=4;i<=8;i++) block(r,lens+i*s,top+(28+i)*s,2*s,2*s,0xaba5b3,255);
    if(query_dirty) {
        SDL_DestroyTexture(query_text);
        query_text=query[0]?label(r,search_font,query):NULL;
        query_dirty=false;
    }
    SDL_Texture *text=query_text?query_text:hint;
    float size=SDL_min(.5f*s,(w-72*s)/text->w);
    text_left(r,text,left+47*s,top+30*s,size,!query_text);
    if((SDL_GetTicks()/550)%2==0)
        block(r,left+45*s+(query_text?text->w*size+4*s:0),top+22*s,SDL_max(1.f,s),16*s,0xff686e,255);
    block(r,left+s,top+59*s,w-2*s,2*s,0x09080d,255);
    if(!matches) centered(r,empty,left+w/2,top+127*s,.5f*s);
    float mx,my;
    SDL_GetMouseState(&mx,&my);
    if(matches>row_count) {
        int rows=row_count-pinned,total=matches-pinned;
        float track=62*s*rows;
        block(r,left+w-6*s,top+(69+62*pinned)*s+track*picker_offset/total,3*s,track*rows/total,0x948794,255);
    }
    for(int i=0;i<row_count && picker_index(i)<matches;i++) {
        int index=picker_index(i),id=visible[index];
        float row=top+(69+62*i)*s;
        hits[FIRST_ROW+i]=(SDL_FRect){(left+9*s)/density,row/density,(w-18*s)/density,57*s/density};
        SDL_FPoint point={mx,my};
        bool hot=SDL_GetMouseFocus()==window && SDL_PointInRectFloat(&point,&hits[FIRST_ROW+i]);
        if(hot || cursor==index)
            block(r,left+9*s,row,w-18*s,57*s,hot?0x463039:0x32232d,255);
        if(selected_row(id)) {
            block(r,left+9*s,row,3*s,57*s,0xff4049,255);
            for(int j=0;j<9;j++)
                block(r,left+w-(40-j*2)*s,row+(30-SDL_abs(j-2)*2)*s,3*s,3*s,0xff6268,255);
        }
        if(id>=2) {
            const LocalInstance *entry=local_instance(id-2);
            if(!entry) continue;
            SDL_Texture *name=cached_label(r,PICKER_NAME+i,entry->name);
            SDL_Texture *info=cached_label(r,PICKER_INFO+i,entry->description);
            float limit=w-78*s;
            block(r,left+22*s,row+14*s,3*s,29*s,entry->pack?0xc2a8ff:0x86d9dc,255);
            if(name) text_left(r,name,left+36*s,row+18*s,SDL_min(.56f*s,limit/name->w),false);
            if(info) text_left(r,info,left+36*s,row+39*s,SDL_min(.46f*s,limit/info->w),true);
            continue;
        }
        SDL_FRect icon={left+22*s,row+13*s,31*s,31*s};
        SDL_RenderTexture(r,logo,NULL,&icon);
        text_left(r,titles[id],left+66*s,row+18*s,.5f*s,false);
        text_left(r,subtitle,left+66*s,row+39*s,.46f*s,true);
    }
}
static SDL_Texture *cached_label(SDL_Renderer *r,int id,const char *text)
{
    if(SDL_strcmp(cached_text[id].text,text)) {
        SDL_DestroyTexture(cached_text[id].texture);
        cached_text[id].texture=label(r,search_font,text);
        SDL_strlcpy(cached_text[id].text,text,sizeof cached_text[id].text);
    }
    return cached_text[id].texture;
}

static void layout_board(void)
{
    SDL_FRect b=sign_bounds();
    float u=b.w/76;
    SDL_zeroa(cells);
    int count=SDL_min(PAGE_SIZE,servers.count-servers.page*PAGE_SIZE);
    for(int i=0;i<=count;i++) {
        int cell=i==count?PAGE_SIZE:i;
        cells[cell]=(SDL_FRect){b.x+(9+15*(i%4))*u,b.y+(6+16*(i/4))*u,13*u,13*u};
    }
    if(servers.page) cells[PAGE_SIZE+1]=(SDL_FRect){b.x,b.y+23*u,8*u,14*u};
    if(servers.count>(servers.page+1)*PAGE_SIZE)
        cells[PAGE_SIZE+2]=(SDL_FRect){b.x+68*u,b.y+23*u,8*u,14*u};
}

static void draw_board(SDL_Renderer *r,float density,int hover)
{
    float u=sign_bounds().w*density/76;
    for(int i=0;i<PAGE_SIZE+3;i++) {
        if(!cells[i].w) continue;
        float x=cells[i].x*density,y=cells[i].y*density;
        bool hot=hover==SLOT+i;
        Uint32 gold=hot?0xfff1cc:0xffb875;
        if(i>PAGE_SIZE) {
            for(int j=-3;j<=3;j++) {
                int dx=i==PAGE_SIZE+1?1+SDL_abs(j):5-SDL_abs(j);
                block(r,x+dx*u,y+(6+j)*u,2*u,u,gold,255);
            }
            continue;
        }
        block(r,x-u,y-u,15*u,15*u,hot?gold:0x321620,255);
        block(r,x,y,13*u,13*u,hot?0x5c3029:0x28141a,255);
        block(r,x,y+13*u,13*u,u,hot?gold:0xab603a,255);
        if(i==PAGE_SIZE) {
            block(r,x+5*u,y+2*u,3*u,9*u,gold,255);
            block(r,x+2*u,y+5*u,9*u,3*u,gold,255);
            continue;
        }
        Server *row=&servers.rows[servers.page*PAGE_SIZE+i];
        SDL_Texture *icon=server_icon(r,i,row);
        if(icon) SDL_RenderTexture(r,icon,NULL,&(SDL_FRect){x,y,13*u,13*u});
        else {
            // A stable grass block variant until Minecraft supplies a favicon.
            Uint32 seed=0;
            for(const char *p=row->host;*p;p++) seed=seed*31+(Uint8)*p;
            static const Uint32 grass[]={0x90b952,0x52afa4,0xe29c46,0xca7471,0x998ad4};
            block(r,x+u,y+u,11*u,11*u,0x955134,255);
            for(int j=0;j<11;j++) {
                block(r,x+(j+1)*u,y+u,u,(3+((seed>>(2*j))%3))*u,grass[seed%5],255);
                block(r,x+(j+1)*u,y+(6+((seed>>j)%5))*u,u,u,j%2?0x653425:0xc78151,255);
            }
            block(r,x+u,y+u,11*u,u,0xffebb2,100);
        }
    }
}

static void draw_join(SDL_Renderer *r,float density,float s,int hover)
{
    SDL_FRect b=sign_bounds();
    float width=336*s,mid=SDL_max(width/2+10*s,(b.x+b.w/2)*density);
    float x=mid-width/2,y=(b.y+b.h/2)*density-71*s;
    char title[320];
    if(!editing) {
        if(hover==ADD) SDL_strlcpy(title,servers.failed?"Cannot read servers.dat":"Add server",sizeof title);
        else if(hover>=SLOT && hover<ADD && servers.page*PAGE_SIZE+hover-SLOT<servers.count)
            SDL_snprintf(title,sizeof title,"%s    |    Right-click to edit",servers.rows[servers.page*PAGE_SIZE+hover-SLOT].host);
        else return;
        y=b.y*density-147*s;
        SDL_Texture *tip=cached_label(r,SIGN_HINT,title);
        if(!tip) return;
        float size=SDL_min(.5f*s,(width-24*s)/tip->w);
        float w=tip->w*size+20*s;
        block(r,mid-w/2,y+112*s,w,28*s,0x100b12,225);
        centered(r,tip,mid,y+126*s,size);
        return;
    }
    hits[JOIN_PANEL]=(SDL_FRect){x/density,y/density,width/density,142*s/density};
    block(r,x-2*s,y-2*s,width+4*s,147*s,0x0d080e,255);
    block(r,x,y,width,142*s,0x21161f,255);
    block(r,x,y,width,2*s,0xff4847,255);
    SDL_snprintf(title,sizeof title,"%s server    /    All versions",editing_row<0?"Add":"Edit");
    SDL_Texture *heading=cached_label(r,JOIN_TITLE,title);
    if(heading) text_left(r,heading,x+14*s,y+21*s,.57f*s,false);
    block(r,x+14*s,y+39*s,width-28*s,34*s,0x0d0b10,255);
    SDL_Texture *field=cached_label(r,JOIN_FIELD,*address?address:"play.example.com:25565");
    if(field) {
        float size=.51f*s,limit=(width-50*s)/size;
        float start=SDL_max(0.f,field->w-limit),len=(field->w-start)*size;
        float left=x+24*s;
        if(replace_address && *address) block(r,left,y+44*s,len,24*s,0x973543,200);
        Uint8 shade=*address?255:154;
        SDL_SetTextureColorMod(field,shade,shade,shade);
        SDL_RenderTexture(r,field,&(SDL_FRect){start,0,field->w-start,field->h},
            &(SDL_FRect){left,y+56*s-field->h*size/2,len,field->h*size});
        if(!replace_address && (SDL_GetTicks()/550)%2==0)
            block(r,left+(*address?len:0),y+47*s,SDL_max(1.f,s),18*s,0xff8480,255);
    }
    SDL_Texture *hint_text=cached_label(r,JOIN_HINT,join_error?join_error:"Enter to save    /    Esc to cancel");
    if(hint_text) text_left(r,hint_text,x+14*s,y+88*s,SDL_min(.45f*s,(width-28*s)/hint_text->w),!join_error);
    for(int i=JOIN_BUTTON;i<=FORGET_BUTTON;i++) {
        bool join=i==JOIN_BUTTON;
        float left=x+(join?222:14)*s;
        hits[i]=(SDL_FRect){left/density,(y+103*s)/density,100*s/density,29*s/density};
        if(!join && editing_row<0) { hits[i]=(SDL_FRect){0}; continue; }
        block(r,left,y+103*s,100*s,29*s,join?(hover==i?0xbe303d:0x912231):(hover==i?0x57414d:0x372b34),255);
        SDL_Texture *t=cached_label(r,join?JOIN_LABEL:FORGET_LABEL,join?"Save":"Remove");
        if(t) centered(r,t,left+50*s,y+117*s,.5f*s);
    }
}


void draw_play(SDL_Renderer *r,float scale,SDL_Texture *logo,int offset)
{

    float density=SDL_GetWindowPixelDensity(window);
    Clay_BoundingBox p=Clay_GetElementData(CLAY_ID("Play")).boundingBox;
    Clay_BoundingBox v=Clay_GetElementData(CLAY_ID("Version")).boundingBox;
    float x=SDL_roundf(p.x*scale),y=SDL_roundf(p.y*scale)-offset;
    float seam=SDL_roundf(v.x*scale),end=SDL_roundf((v.x+v.width)*scale);
    float h=SDL_roundf(p.height*scale);
    SDL_FRect left={x,y,seam-x,h},right={seam,y,end-seam,h};
    hits[PLAY_FACE]=(SDL_FRect){x/density,y/density,left.w/density,h/density};
    hits[SWITCH]=(SDL_FRect){seam/density,y/density,right.w/density,h/density};
    float mx,my;
    SDL_GetMouseState(&mx,&my);
    refresh_servers();
    update_icons();
    layout_board();
    int hover=SDL_GetMouseFocus()==window?hit(mx,my):OUTSIDE;
    draw_board(r,density,hover);
    float px=SDL_max(1.f,SDL_roundf(h/32));
    bool play_down=hover==PLAY_FACE && pressed==PLAY_FACE;
    bool switch_down=hover==SWITCH && pressed==SWITCH;
    segment(r,left,PLAY_FACE,hover==PLAY_FACE,play_down,px);
    segment(r,right,SWITCH,hover==SWITCH || focused || opened,switch_down,px);
    float cy=SDL_roundf(y+h/2-1.5f*px);
    float py=cy+(play_down?2*px:0),vy=cy+(switch_down?2*px:0);
    float unit=h/64;
    float center=SDL_roundf(x+left.w/2);
    // Keep the glyphs legible on luminous palettes such as mint and white.
    Uint32 face=tint(0xee3038,prefs.accent);
    bool bright=(face>>16)*24+((face>>8)&255)*66+(face&255)*10>14500;
    Uint32 ink=bright?0x120a10:0xfff9f2;
    if(*prefs.instance_id && !instance_label) instance_label=label(r,search_font,instance_name);
    SDL_Texture *selection=*prefs.instance_id && instance_label?instance_label:numbers[prefs.version_index];
    float selection_size=SDL_min(.46f*unit,(right.w-12*unit)/selection->w);
    SDL_SetTextureColorMod(activity_text?activity_text:play_text,bright?18:255,bright?12:255,bright?18:255);
    if(activity_text) {
        float size=SDL_min(.53f*unit,(left.w-18*unit)/activity_text->w);
        centered(r,activity_text,center,cy,size);
        centered(r,cancellable?cancel_text:selection,seam+right.w/2,vy,cancellable?.53f*unit:selection_size);
        if(percent>=0) {
            block(r,x+6*px,y+h-6*px,left.w-12*px,2*px,0x650b1c,220);
            block(r,x+6*px,y+h-6*px,(left.w-12*px)*percent/100.f,2*px,0xffefe8,255);
        }
        return;
    }
    // A pixel triangle cut to the same grid as the forest.
    float dot=SDL_max(1.f,SDL_roundf(3*unit));
    for(int i=0;i<5;i++)
        block(r,SDL_roundf(center-47*unit)+i*dot,SDL_roundf(py-(4.5f-i)*dot),
              dot,(9-2*i)*dot,ink,255);
    centered(r,play_text,center+14*unit,py,.48f*unit);
    centered(r,selection,seam+right.w/2,vy,selection_size);
    if(switch_down==false && hover==SWITCH && !opened && *prefs.instance_id) {
        float size=SDL_min(.55f*unit,(end-x-16*unit)/selection->w);
        block(r,x,y-34*unit,end-x,30*unit,0x15121c,245);
        centered(r,selection,(x+end)/2,y-19*unit,size);
    }
    if(focused) {
        block(r,seam+right.w*.31f,y+h-5*px,right.w*.38f,px,0xffe6dc,255);
    }
    if(opened) draw_menu(r,logo,x,end,y,h,density);
    if(editing || hover>=SLOT) draw_join(r,density,SDL_max(.82f,unit),hover);
}
