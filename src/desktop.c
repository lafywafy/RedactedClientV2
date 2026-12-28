#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "settings.h"
#include "game.h"
#include <string.h>

SDL_Surface *launcher_icon;
static SDL_Tray *tray;
static void SDLCALL restore(void *data,SDL_TrayEntry *entry) {
    SDL_ShowWindow(data);
    SDL_RestoreWindow(data);
    SDL_RaiseWindow(data);
}
static void SDLCALL quit(void *data,SDL_TrayEntry *entry) {
    SDL_Event e={.type=SDL_EVENT_QUIT};
    SDL_PushEvent(&e);
}
bool close_window(SDL_Window *w) {
    return tray && prefs.tray && SDL_HideWindow(w);
}
#ifdef _WIN32
static HANDLE pipe_handle=INVALID_HANDLE_VALUE;
static void disconnect_rpc(void) {
    if(pipe_handle!=INVALID_HANDLE_VALUE) CloseHandle(pipe_handle);
    pipe_handle=INVALID_HANDLE_VALUE;
}
static bool send_frame(DWORD op,const char *body,DWORD size) {
    DWORD written,header[]={op,size};
    return WriteFile(pipe_handle,header,8,&written,NULL) && written==8 &&
           WriteFile(pipe_handle,body,size,&written,NULL) && written==size;
}
static void rpc_tick(void) {
    static const char id[]="1586921966168842343";
    static Uint64 retry,deadline;
    static int playing;
    static bool ready;
    if(!prefs.discord) {
        disconnect_rpc();
        retry=0;
        return;
    }
    Uint64 now=SDL_GetTicks();
    char msg[512];
    if(pipe_handle==INVALID_HANDLE_VALUE) {
        if(now<retry) return;
        retry=now+15000;
        for(int i=0;i<10;i++) {
            SDL_snprintf(msg,sizeof msg,"\\\\.\\pipe\\discord-ipc-%d",i);
            pipe_handle=CreateFileA(msg,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,
                                    SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,NULL);
            if(pipe_handle!=INVALID_HANDLE_VALUE) break;
        }
        if(pipe_handle==INVALID_HANDLE_VALUE) return;
        ready=false; playing=-1; deadline=now+8000;
        SDL_snprintf(msg,sizeof msg,"{\"v\":1,\"client_id\":\"%s\"}",id);
        if(!send_frame(0,msg,(DWORD)strlen(msg))) disconnect_rpc();
        return;
    }
    DWORD avail,h[2],got;
    if(!PeekNamedPipe(pipe_handle,h,8,&got,&avail,NULL) || (!ready && now>deadline)) goto fail;
    if(got==8) {
        if(h[1]>65535 || h[0]==2) goto fail;
        if(avail<h[1]+8) return;
        char *body=SDL_malloc(h[1]+1);
        if(!body) goto fail;
        DWORD len=h[1];
        bool ok=ReadFile(pipe_handle,h,8,&got,NULL) && got==8 &&
            ReadFile(pipe_handle,body,len,&got,NULL) && got==len;
        body[len]=0;
        if(ok && h[0]==3) ok=send_frame(4,body,len);
        if(ok && h[0]==1 && strstr(body,"\"READY\"")) ready=true;
        SDL_free(body);
        if(!ok) goto fail;
    }
    if(ready && playing!=game_running()) {
        playing=game_running();
        SDL_snprintf(msg,sizeof msg,"{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%lu,\"activity\":{\"details\":\"%s\"}},\"nonce\":\"%llu\"}",
            GetCurrentProcessId(),playing?"Playing Minecraft":"In the launcher",(unsigned long long)now);
        if(!send_frame(1,msg,(DWORD)strlen(msg))) goto fail;
    }
    return;
fail:
    disconnect_rpc();
}
#endif
void desktop_tick(SDL_Window *w) {
    if(tray && !prefs.tray) { SDL_DestroyTray(tray); tray=NULL; }
    if(!tray && prefs.tray) {
        tray=SDL_CreateTray(launcher_icon,"Redacted Client");
        SDL_TrayMenu *menu=tray?SDL_CreateTrayMenu(tray):NULL;
        SDL_TrayEntry *show=menu?SDL_InsertTrayEntryAt(menu,-1,"Open Redacted Client",SDL_TRAYENTRY_BUTTON):NULL;
        SDL_TrayEntry *exit_item=menu?SDL_InsertTrayEntryAt(menu,-1,"Quit",SDL_TRAYENTRY_BUTTON):NULL;
        if(show && exit_item) {
            SDL_SetTrayEntryCallback(show,restore,w);
            SDL_SetTrayEntryCallback(exit_item,quit,NULL);
        } else {
            if(tray) SDL_DestroyTray(tray);
            tray=NULL; prefs.tray=false;
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"System tray","Could not create the tray menu.",w);
        }
    }
#ifdef _WIN32
    rpc_tick();
#endif
}
void desktop_quit(void) {
    if(tray) SDL_DestroyTray(tray);
#ifdef _WIN32
    disconnect_rpc();
#endif
}
