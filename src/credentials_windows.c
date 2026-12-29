#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include "credentials.h"

static bool location(char path[1200],const char *id) {
    const char *root=SDL_getenv("LOCALAPPDATA");
    char dir[1100];
    if(!root || !*root || SDL_snprintf(dir,sizeof dir,"%s/Redacted Client V2/auth",root)>=(int)sizeof dir ||
       !SDL_CreateDirectory(dir)) return false;
    SDL_snprintf(path,1200,"%s/%s.dat",dir,id);
    return true;
}

bool secret_save(const char *id,const char *value) {
    char path[1200],tmp[1210];
    if(!location(path,id)) return false;
    DATA_BLOB input={(DWORD)SDL_strlen(value),(BYTE *)value},output={0};
    DATA_BLOB entropy={32,(BYTE *)id};
    if(!CryptProtectData(&input,L"Redacted Client V2",&entropy,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&output)) return false;
    SDL_snprintf(tmp,sizeof tmp,"%s.tmp",path);
    bool ok=SDL_SaveFile(tmp,output.pbData,output.cbData) && replace_account_file(tmp,path);
    if(!ok) SDL_RemovePath(tmp);
    LocalFree(output.pbData);
    return ok;
}

char *secret_load(const char *id) {
    char path[1200];
    SDL_PathInfo info;
    if(!location(path,id)) { SDL_SetError("Cannot access the local account folder."); return NULL; }
    if(!SDL_GetPathInfo(path,&info)) { SDL_SetError("Saved login file missing or inaccessible."); return NULL; }
    if(!info.size || info.size>65536) { SDL_SetError("Invalid saved login file size."); return NULL; }
    size_t n=0;
    void *bytes=SDL_LoadFile(path,&n);
    if(!bytes || n!=info.size) {
        SDL_free(bytes);
        SDL_SetError("Could not read the saved login file.");
        return NULL;
    }
    DATA_BLOB input={(DWORD)n,bytes},output={0},entropy={32,(BYTE *)id};
    char *value=NULL;
    if(CryptUnprotectData(&input,NULL,&entropy,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&output)) {
        if(output.cbData) value=SDL_strndup((char *)output.pbData,output.cbData);
        SecureZeroMemory(output.pbData,output.cbData);
        LocalFree(output.pbData);
        if(!value) SDL_SetError("Empty saved login.");
    } else SDL_SetError("Windows could not decrypt this login (DPAPI error %lu).",(unsigned long)GetLastError());
    SDL_free(bytes);
    return value;
}

bool secret_remove(const char *id) {
    char path[1200];
    return location(path,id) && SDL_RemovePath(path);
}
