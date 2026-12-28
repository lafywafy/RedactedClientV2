#include "settings.h"
#include <stdlib.h>

// Split without invoking a shell or expanding variables in JVM/game arguments.
static bool split_args(char *text,const char **out,int *count,int limit) {
    char *dst=text;
    while(*text) {
        while(*text==' ' || *text=='\t') text++;
        if(!*text) break;
        if(*count>=limit) return false;
        out[(*count)++]=dst;
        bool quoted=false;
        while(*text) {
            char c=*text++;
            if(c=='"') quoted=!quoted;
            else if(!quoted && (c==' ' || c=='\t')) break;
            else *dst++=c;
        }
        if(quoted) return false;
        *dst++=0;
    }
    out[*count]=NULL;
    return true;
}
static char post_command[1024];
SDL_Process *run_hook(const char *command) {
#ifdef _WIN32
    char path[1024];
    UINT len=GetSystemDirectoryA(path,sizeof path);
    if(!len || len>=sizeof path-10) return NULL;
    SDL_strlcat(path,"\\cmd.exe",sizeof path);
    const char *args[]={path,"/d","/s","/c",command,NULL};
#else
    const char *args[]={"/bin/sh","-c",command,NULL};
#endif
    return SDL_CreateProcess(args,false);
}

#ifdef _WIN32
static wchar_t gpu_path[1100],original[2048],applied[2100];
static DWORD original_size;
static HKEY gpu_key;
static Uint64 restore_at;
void restore_gpu(void) {
    if(!gpu_key) return;
    wchar_t current[2100]={0};
    DWORD size=sizeof current;
    if(RegQueryValueExW(gpu_key,gpu_path,NULL,NULL,(BYTE*)current,&size)==ERROR_SUCCESS &&
        size==(wcslen(applied)+1)*sizeof(wchar_t) && !memcmp(current,applied,size)) {
        if(original_size) RegSetValueExW(gpu_key,gpu_path,0,REG_SZ,(BYTE*)original,original_size);
        else RegDeleteValueW(gpu_key,gpu_path);
    }
    RegCloseKey(gpu_key); gpu_key=NULL;
}
static void apply_gpu(const char *java) {
    restore_gpu();
    if(!prefs.gpu) return;
    wchar_t file[1050];
    if(!MultiByteToWideChar(CP_UTF8,0,java,-1,file,1050)) return;
    DWORD length=GetFullPathNameW(file,1100,gpu_path,NULL);
    if(!length || length>=1100) return;
    HKEY key;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\DirectX\\UserGpuPreferences",
         0,NULL,0,KEY_QUERY_VALUE|KEY_SET_VALUE,NULL,&key,NULL)!=ERROR_SUCCESS) return;
    DWORD type=0;
    original_size=sizeof original;
    LONG result=RegQueryValueExW(key,gpu_path,NULL,&type,(BYTE*)original,&original_size);
    if(result==ERROR_FILE_NOT_FOUND) original_size=0;
    else if(result!=ERROR_SUCCESS || type!=REG_SZ || original_size>=sizeof original) { RegCloseKey(key); return; }
    wchar_t copy[2049]={0};
    if(original_size) memcpy(copy,original,original_size);
    applied[0]=0;
    wchar_t *ctx=NULL;
    for(wchar_t *p=wcstok_s(copy,L";",&ctx);p;p=wcstok_s(NULL,L";",&ctx)) {
        if(_wcsnicmp(p,L"GpuPreference=",14)) { wcscat(applied,p); wcscat(applied,L";"); }
    }
    wcscat(applied,prefs.gpu==2?L"GpuPreference=2;":L"GpuPreference=1;");
    if(RegSetValueExW(key,gpu_path,0,REG_SZ,(BYTE*)applied,(wcslen(applied)+1)*sizeof(wchar_t))) {
        RegCloseKey(key); return;
    }
    gpu_key=key;
    restore_at=SDL_GetTicks()+120000;
}
static int compare_env(const void *x,const void *y) {
    return SDL_strcasecmp(*(const char *const *)x,*(const char *const *)y);
}
static wchar_t *game_environment(void) {
    SDL_Environment *env=SDL_CreateEnvironment(true);
    if(!env) return NULL;
    char input[1024]; SDL_strlcpy(input,prefs.field[ENV_VARS],sizeof input);
    const char *vars[129]; int count=0;
    bool ok=split_args(input,vars,&count,128);
    for(int i=0;ok && i<count;i++) {
        char *key=(char*)vars[i],*value=strchr(key,'=');
        if(!value || value==key) { ok=false; break; }
        *value++=0;
        ok=SDL_SetEnvironmentVariable(env,key,value,true);
    }
    char **list=ok?SDL_GetEnvironmentVariables(env):NULL;
    SDL_DestroyEnvironment(env);
    if(!list) return NULL;
    int n=0,size=1;
    while(list[n]) size+=(int)strlen(list[n++])+1;
    qsort(list,n,sizeof *list,compare_env);
    wchar_t *block=SDL_calloc(size,sizeof *block);
    for(int i=0,pos=0;block && i<n;i++) {
        int added=MultiByteToWideChar(CP_UTF8,0,list[i],-1,block+pos,size-pos);
        if(!added) { SDL_free(block); block=NULL; break; }
        pos+=added;
    }
    SDL_free(list);
    return block;
}
#else
void restore_gpu(void) {}
#endif
