#include "../src/topbar.h"
#include "../src/inventory.h"
#include "../src/play.h"
#include "../src/clearing.h"
#include <stdio.h>
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"failed at %d: %s\n",__LINE__,#x);return 1;} } while(0)

static bool click(SDL_Window *w,float from,float to,float y)
{
    SDL_Event e={0};
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button=SDL_BUTTON_LEFT;
    e.button.x=from;
    e.button.y=y;
    if(!handle_bar_event(w,&e)) return false;
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.x=to;
    return handle_bar_event(w,&e);
}

static bool key(SDL_Window *w,SDL_Keycode code)
{
    SDL_Event e={0};
    e.type=SDL_EVENT_KEY_DOWN;
    e.key.key=code;
    return handle_bar_event(w,&e);
}

int main(void)
{
    SDL_Window *w=NULL;
    SDL_Renderer *r=NULL;
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    CHECK(SDL_CreateWindowAndRenderer("Play test",1250,680,SDL_WINDOW_HIDDEN,&w,&r));
    SDL_Surface *icon=SDL_CreateSurface(32,32,SDL_PIXELFORMAT_RGBA32);
    CHECK(icon && init_bar(r,icon));
    SDL_DestroySurface(icon);
    CHECK(draw_ui(r,1250,65,615));
    CHECK(!SDL_strcmp(selected_version(),"1.8"));
    SDL_Event play={0};
    play.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    play.button.button=SDL_BUTTON_LEFT;
    play.button.x=560; play.button.y=601;
    CHECK(play_event(&play) && !take_play_request());
    play.type=SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(play_event(&play) && take_play_request() && !take_play_request());
    play_status("Assets  52%",52,true);
    CHECK(draw_ui(r,1250,65,615));
    play.button.x=770;
    play.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    CHECK(play_event(&play));
    play.type=SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(play_event(&play) && take_play_request());
    play_status("",-1,false);
    CHECK(click(w,770,560,601) && !SDL_strcmp(selected_version(),"1.8"));
    CHECK(click(w,770,770,601) && !SDL_strcmp(selected_version(),"1.8"));
    CHECK(draw_ui(r,1250,65,615));
    CHECK(click(w,610,610,524) && !SDL_strcmp(selected_version(),"26.4"));
    CHECK(click(w,690,690,601) && draw_ui(r,1250,65,615));
    CHECK(click(w,610,610,462) && !SDL_strcmp(selected_version(),"1.8"));
    CHECK(key(w,SDLK_TAB) && key(w,SDLK_RETURN) && key(w,SDLK_DOWN));
    CHECK(key(w,SDLK_RETURN) && !SDL_strcmp(selected_version(),"26.4"));
    CHECK(key(w,SDLK_ESCAPE) && key(w,SDLK_LEFT));
    CHECK(!SDL_strcmp(selected_version(),"26.4"));
    CHECK(click(w,770,770,601) && key(w,SDLK_ESCAPE));
    CHECK(click(w,610,610,462) && !SDL_strcmp(selected_version(),"26.4"));
    for(int page=WARDROBE; page<=SHOP; page+=2) {
        select_page(page);
        CHECK(draw_ui(r,1250,65,615));
        CHECK(click(w,770,770,601) && !SDL_strcmp(selected_version(),"26.4"));
    }
    select_page(HOME);
    defaults(&prefs,w);
    CHECK(prefs.discord && prefs.fullscreen && !prefs.close && !prefs.tray && !prefs.maximized);
    CHECK(SDL_CreateDirectory("settings-sandbox"));
    SDL_strlcpy(data_root,"settings-sandbox/",sizeof data_root);
    CHECK(draw_ui(r,1250,52,628));
    CHECK(click(w,27,27,26) && current_page()==SETTINGS);
    draw_options(r,NULL,1250,628,52,0);
    CHECK(click(w,1160,1160,186) && key(w,SDLK_ESCAPE));
    CHECK(current_page()==HOME && !prefs.maximized);
    CHECK(click(w,27,27,26) && current_page()==SETTINGS);
    draw_options(r,NULL,1250,628,52,0);
    CHECK(click(w,1160,1160,186));
    CHECK(click(w,1160,1160,450));
    CHECK(click(w,1130,1130,643) && prefs.maximized && current_page()==HOME);
    Preferences check={.discord=true};
    read_preferences(&check);
    CHECK(check.maximized && !check.discord && check.fullscreen && !SDL_strcmp(check.field[MEMORY],"2048"));
    char *saved=SDL_LoadFile("settings-sandbox/settings.json",NULL);
    CHECK(saved && !SDL_strstr(saved,"discordId"));
    SDL_free(saved);
    for(int i=1;i<7;i++) {
        open_options(w,i);
        draw_options(r,NULL,1250,628,52,0);
        CHECK(key(w,SDLK_ESCAPE));
        stop_scan();
    }
    CHECK(SDL_SetWindowSize(w,640,360));
    CHECK(draw_ui(r,640,52,308));
    CHECK(click(w,27,27,26) && current_page()==SETTINGS);
    draw_options(r,NULL,640,308,52,0);
    CHECK(click(w,580,580,222)); // Close launcher
    SDL_Event shortcut={.type=SDL_EVENT_KEY_DOWN};
    shortcut.key.key=SDLK_K;
    shortcut.key.mod=SDL_KMOD_CTRL;
    CHECK(handle_bar_event(w,&shortcut));
    SDL_Event query={.type=SDL_EVENT_TEXT_INPUT};
    query.text.text="gpu";
    CHECK(handle_bar_event(w,&query) && key(w,SDLK_RETURN));
    draw_options(r,NULL,640,308,52,0);
    CHECK(click(w,581,581,272)); // Dedicated GPU
    CHECK(click(w,64,64,205));   // Appearance
    draw_options(r,NULL,640,308,52,0);
    CHECK(click(w,529,529,254)); // Blue
    CHECK(click(w,581,581,339) && current_page()==HOME);
    CHECK(prefs.close && prefs.gpu==2 && prefs.accent==5);
    CHECK(draw_ui(r,640,52,308));
    CHECK(click(w,388,388,322) && draw_ui(r,640,52,308));
    SDL_Event search={0};
    search.type=SDL_EVENT_TEXT_INPUT;
    search.text.text="1.8";
    CHECK(handle_bar_event(w,&search) && draw_ui(r,640,52,308));
    CHECK(key(w,SDLK_RETURN) && !SDL_strcmp(selected_version(),"1.8"));
    CHECK(click(w,388,388,322) && draw_ui(r,640,52,308));
    CHECK(click(w,320,320,262) && !SDL_strcmp(selected_version(),"26.4"));
    SDL_SetRenderViewport(r,&(SDL_Rect){0,52,640,308});
    draw_page(r,640,308,1);
    SDL_SetRenderViewport(r,NULL);
    SDL_FRect board=sign_bounds();
    CHECK(board.x>0 && board.x+board.w<320 && board.y>52 && board.y+board.h<310);
    SDL_Event sign={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};
    sign.button.button=SDL_BUTTON_LEFT;
    sign.button.x=board.x+board.w/2;
    sign.button.y=board.y+board.h/2;
    CHECK(play_event(&sign));
    sign.type=SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(play_event(&sign) && draw_ui(r,640,52,308));
    SDL_Event enter;
    SDL_zero(enter);
    enter.type=SDL_EVENT_KEY_DOWN;
    enter.key.key=SDLK_RETURN;
    search.text.text="bad:70000";
    CHECK(play_event(&search) && play_event(&enter) && !take_play_request());
    shortcut.key.key=SDLK_A;
    CHECK(play_event(&shortcut));
    search.text.text="play.example.net:25566";
    CHECK(play_event(&search) && play_event(&enter) && take_play_request()==PLAY_JOIN);
    read_preferences(&check);
    CHECK(!SDL_strcmp(check.field[SERVER_26],search.text.text) && !*check.field[SERVER_18]);
    sign.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    CHECK(play_event(&sign));
    sign.type=SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(play_event(&sign) && take_play_request()==PLAY_JOIN);
    CHECK(play_event(&enter) && take_play_request()==PLAY_STANDARD);
    sign.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    sign.button.button=SDL_BUTTON_RIGHT;
    CHECK(play_event(&sign) && draw_ui(r,640,52,308));
    CHECK(key(w,SDLK_ESCAPE) && !take_play_request());
    shortcut.key.key=SDLK_J;
    shortcut.key.repeat=false;
    CHECK(handle_bar_event(w,&shortcut) && SDL_TextInputActive(w));
    CHECK(draw_ui(r,640,52,308));
    CHECK(click(w,52,52,182) && !SDL_TextInputActive(w) && !*prefs.field[SERVER_26]);
    destroy_bar();
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(w);
    SDL_Quit();
    return 0;
}


