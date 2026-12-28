#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif
#include "inventory.h"
#include <string.h>
#include <stdlib.h>

Inventory inventory;
static Inventory next;
int task;
Installation job;
static SDL_Thread *thread;
static SDL_AtomicInt finished;
static int category;

static bool ordinary(const char *path) {
#ifdef _WIN32
    wchar_t file[2048];
    if(!MultiByteToWideChar(CP_UTF8,0,path,-1,file,2048)) return false;
    DWORD flags=GetFileAttributesW(file);
    return flags!=INVALID_FILE_ATTRIBUTES && !(flags&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE));
#else
    struct stat s;
    return !lstat(path,&s) && !S_ISLNK(s.st_mode);
#endif
}
static void attribute(char *out,const char *release,const char *key) {
    const char *v=strstr(release,key);
    if(!v) return;
    v+=strlen(key);
    size_t n=strcspn(v,"\"\r\n");
    SDL_strlcpy(out,v,SDL_min(n,79)+1);
}
void add_home(Inventory *inv,const char *home) {
    if(!home || !*home || !strcmp(home,"managed") || inv->count>=128 || strlen(home)>990) return;
    Runtime item={0};
    SDL_strlcpy(item.home,home,sizeof item.home);
    for(char *p=item.home;*p;p++) if(*p=='\\') *p='/';
    size_t len=strlen(item.home);
    while(len && item.home[len-1]=='/') item.home[--len]=0;
    for(int i=0;i<inv->count;i++) if(!SDL_strcasecmp(inv->items[i].home,item.home)) return;
    char path[1100];
#ifdef _WIN32
    SDL_snprintf(path,sizeof path,"%s/bin/javaw.exe",item.home);
#else
    SDL_snprintf(path,sizeof path,"%s/bin/java",item.home);
#endif
    SDL_PathInfo info;
    if(!SDL_GetPathInfo(path,&info) || info.type!=SDL_PATHTYPE_FILE) return;
    SDL_snprintf(path,sizeof path,"%s/release",item.home);
    if(!ordinary(path) || !SDL_GetPathInfo(path,&info) || info.type!=SDL_PATHTYPE_FILE || info.size>65536) return;
    char *raw=SDL_LoadFile(path,NULL);
    if(!raw) return;
    attribute(item.version,raw,"JAVA_VERSION=\"");
    attribute(item.vendor,raw,"IMPLEMENTOR=\"");
    SDL_free(raw);
    if(!*item.vendor) SDL_strlcpy(item.vendor,"Java",80);
    item.major=atoi(!strncmp(item.version,"1.",2)?item.version+2:item.version);
    if(item.major>0) inv->items[inv->count++]=item;
}
static bool partial(const char *name) {
    size_t len=strlen(name);
    if(len<8 || strcmp(name+len-5,".part")) return false;
    size_t i=len-5;
    while(i && SDL_isdigit(name[i-1])) i--;
    return i>1 && i<len-5 && name[i-1]=='.';
}
static SDL_EnumerationResult SDLCALL walk(void *data,const char *dir,const char *name) {
    if(SDL_GetAtomicInt(&job.cancel)) return SDL_ENUM_SUCCESS;
    char path[1600];
    if(SDL_snprintf(path,sizeof path,"%s%s",dir,name)>=(int)sizeof path || !ordinary(path)) return SDL_ENUM_CONTINUE;
    SDL_PathInfo info;
    if(!SDL_GetPathInfo(path,&info)) return SDL_ENUM_CONTINUE;
    bool storage=task==STORAGE || task==CLEAN;
    if(storage && !data) {
        const char *names[]={"assets","libraries","runtime","instances"};
        category=4;
        for(int i=0;i<4;i++) if(!strcmp(name,names[i])) category=i;
    }
    if(info.type==SDL_PATHTYPE_DIRECTORY) {
        SDL_EnumerateDirectory(path,walk,&next);
    } else if(storage) {
        if(category<3 && partial(name)) {
            if(task==CLEAN && SDL_RemovePath(path)) { next.removed++; return SDL_ENUM_CONTINUE; }
            next.unused+=info.size;
            next.leftovers++;
        }
        next.bytes[category]+=info.size;
    } else if(!strcmp(name,"release")) add_home(&next,dir);
    return SDL_ENUM_CONTINUE;
}
static int SDLCALL collect(void *unused) {
    if(task==STORAGE || task==CLEAN) {
        if(*data_root && ordinary(data_root)) SDL_EnumerateDirectory(data_root,walk,NULL);
    } else {
        if(task==JAVA8 || task==JAVA25) prepare_game(&job);
        if(task==DETECT) {
#ifdef _WIN32
            DWORD disks=GetLogicalDrives();
            for(int i=0;i<26 && !SDL_GetAtomicInt(&job.cancel);i++) if(disks&(1u<<i)) {
                char root[]="A:\\";
                root[0]+=i;
                UINT type=GetDriveTypeA(root);
                if(type==DRIVE_FIXED || type==DRIVE_REMOVABLE) SDL_EnumerateDirectory(root,walk,NULL);
            }
#else
            SDL_EnumerateDirectory("/",walk,NULL);
#endif
        } else {
            char path[1100];
            SDL_snprintf(path,sizeof path,"%sruntime",data_root);
            if(*data_root && ordinary(path)) SDL_EnumerateDirectory(path,walk,NULL);
            const char *keys[]={"JAVA_HOME","JAVA8_HOME","JAVA25_HOME","REDACTED_JAVA_8","REDACTED_JAVA_25"};
            for(int i=0;i<5;i++) add_home(&next,SDL_getenv(keys[i]));
        }
    }
    SDL_SetAtomicInt(&finished,1);
    return 0;
}
void scan(int action,const Preferences *p) {
    if(task) return;
    task=action;
    SDL_zero(job);
    job.runtime_only=true;
    job.version=action==JAVA8?"1.8":"26.4";
    next=inventory;
    if(task==STORAGE || task==CLEAN) {
        SDL_zeroa(next.bytes);
        next.unused=next.leftovers=next.removed=0;
    } else {
        next.count=0;
        add_home(&next,p->field[J8_PATH]);
        add_home(&next,p->field[J25_PATH]);
        for(int i=0;i<inventory.count;i++) add_home(&next,inventory.items[i].home);
    }
    SDL_SetAtomicInt(&finished,0);
    thread=SDL_CreateThread(collect,"Launcher inventory",NULL);
    if(!thread) task=IDLE;
}
void check_inventory(SDL_Window *w) {
    if(!thread || !SDL_GetAtomicInt(&finished)) return;
    SDL_WaitThread(thread,NULL);
    thread=NULL;
    inventory=next;
    task=IDLE;
    if(job.error && !SDL_GetAtomicInt(&job.cancel)) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Java",job.error,w);
}
void stop_scan(void) {
    SDL_SetAtomicInt(&job.cancel,1);
    if(thread) SDL_WaitThread(thread,NULL);
    thread=NULL; task=IDLE;
}
