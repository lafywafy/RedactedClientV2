#include "settings.h"
#include "../vendor/cJSON.h"
#include <string.h>
#include <stdlib.h>

Preferences prefs={.fullscreen=true,.discord=true,.ambience=30};
const char *const versions[2]={"1.8","26.4"};
char data_root[1024];
const char *themes[]={"Red","Orange","Gold","Green","Cyan","Blue","Violet","Pink","Black & white","Mint","Lavender","Ice"};
static const Uint32 palette[]={0xff353d,0xff8435,0xffcc35,0x35ff83,0x35e4ff,0x357bff,0x9e35ff,0xff359e,0xffffff,0x4af5c3,0xba9aff,0xabeaff};
Uint32 tint(Uint32 c,int theme) {
    if(theme<=0 || theme>=THEMES) return c;
    int r=c>>16,g=(c>>8)&255,b=c&255,lo=SDL_min(g,b);
    if(r<=lo) return c;
    Uint32 p=palette[theme],out=0;
    for(int k=0;k<=16;k+=8) {
        int v=lo+(r-lo)*SDL_max(0,(int)((p>>k)&255)-53)/202;
        if(theme==8) v=lo+(r-lo)*(r==255?4:3)/4;
        out|=(Uint32)v<<k;
    }
    return out;
}
static const char *keys[]={"width","height","memoryMB","jvm","arguments","environment","preLaunch","wrapper","postExit","java8","java25","server18","server26"};
void defaults(Preferences *p,SDL_Window *w) {
    *p=(Preferences){.discord=true,.fullscreen=true,.ambience=30};
    const SDL_DisplayMode *mode=SDL_GetDesktopDisplayMode(w?SDL_GetDisplayForWindow(w):SDL_GetPrimaryDisplay());
    SDL_snprintf(p->field[WIDTH_PX],1024,"%d",mode?mode->w:1280);
    SDL_snprintf(p->field[HEIGHT_PX],1024,"%d",mode?mode->h:720);
    SDL_strlcpy(p->field[MEMORY],"2048",1024);
}
void load_settings(SDL_Window *w) {
    defaults(&prefs,w);
    char *dir=SDL_GetPrefPath(NULL,"Redacted Client V2");
    if(!dir) return;
    SDL_strlcpy(data_root,dir,sizeof data_root);
    SDL_free(dir);
    read_preferences(&prefs);
}
void read_preferences(Preferences *p) {
    char path[1100];
    SDL_snprintf(path,sizeof path,"%ssettings.json",data_root);
    char *raw=SDL_LoadFile(path,NULL);
    if(!raw) return;
    cJSON *j=cJSON_Parse(raw);
    SDL_free(raw);
    if(!j) return;
    cJSON *v;
#define READ_BOOL(k) if(cJSON_IsBool(v=cJSON_GetObjectItem(j,#k))) p->k=cJSON_IsTrue(v)
    READ_BOOL(discord); READ_BOOL(maximized); READ_BOOL(tray); READ_BOOL(close); READ_BOOL(fullscreen);
    v=cJSON_GetObjectItem(j,"accent");
    if(cJSON_IsNumber(v) && v->valueint>=0 && v->valueint<THEMES) p->accent=v->valueint;
    v=cJSON_GetObjectItem(j,"gpu");
    if(cJSON_IsNumber(v) && v->valueint>=0 && v->valueint<3) p->gpu=v->valueint;
    v=cJSON_GetObjectItem(j,"ambience");
    if(cJSON_IsNumber(v)) p->ambience=SDL_clamp(v->valueint,0,100);
    v=cJSON_GetObjectItem(j,"selectedVersion");
    const char *id=cJSON_GetStringValue(cJSON_GetObjectItem(j,"selectedInstance"));
    if(id && strlen(id)==29 && !strncmp(id,"user-",5) && strspn(id+5,"0123456789abcdef")==24)
        SDL_strlcpy(p->instance_id,id,sizeof p->instance_id);
    if(cJSON_IsString(v)) {
        for(int i=0;i<SDL_arraysize(versions);i++) {
            if(!SDL_strcmp(v->valuestring,versions[i])) p->version_index=i;
        }
    }
    for(int i=0;i<FIELD_COUNT;i++) {
        v=cJSON_GetObjectItem(j,keys[i]);
        if(cJSON_IsString(v)) SDL_strlcpy(p->field[i],v->valuestring,1024);
    }
    cJSON_Delete(j);
}
bool save_settings(const Preferences *p) {
    if(!*data_root) return false;
    cJSON *j=cJSON_CreateObject();
    if(!j) return false;
#define WRITE_BOOL(k) cJSON_AddBoolToObject(j,#k,p->k)
    WRITE_BOOL(discord); WRITE_BOOL(maximized); WRITE_BOOL(tray); WRITE_BOOL(close); WRITE_BOOL(fullscreen);
    cJSON_AddNumberToObject(j,"accent",p->accent);
    cJSON_AddNumberToObject(j,"gpu",p->gpu);
    cJSON_AddNumberToObject(j,"ambience",p->ambience);
    cJSON_AddStringToObject(j,"selectedVersion",versions[p->version_index]);
    if(*p->instance_id) cJSON_AddStringToObject(j,"selectedInstance",p->instance_id);
    for(int i=0;i<FIELD_COUNT;i++) cJSON_AddStringToObject(j,keys[i],p->field[i]);
    char *raw=cJSON_Print(j);
    cJSON_Delete(j);
    if(!raw) return false;
    char path[1100],tmp[1100];
    SDL_snprintf(path,sizeof path,"%ssettings.json",data_root);
    SDL_snprintf(tmp,sizeof tmp,"%s.tmp",path);
    bool ok=SDL_SaveFile(tmp,raw,strlen(raw)) && SDL_RenamePath(tmp,path);
    cJSON_free(raw);
    return ok;
}
