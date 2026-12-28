#include "../src/game.c"
#include <stdio.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"Failed line %d\n",__LINE__); return 1; } } while(0)

static int calls;
static const char *option(const char *const *args,const char *name) {
    for(;*args;args++) if(!strcmp(*args,name)) return args[1];
    return NULL;
}
static bool inspect(const char *dir,const char *const *args) {
    calls++;
    if(strcmp(args[0],"test wrapper") || !option(args,"-Xmx4096M") ||
       !option(args,"-Dtest=two words") || !option(args,"--fullscreen") ||
       strcmp(option(args,"--width"),"1440") || strcmp(option(args,"--height"),"900") ||
       strcmp(option(args,"--test"),"extra argument")) return false;
    if(strcmp(dir,"Test instance") || strcmp(option(args,"--gameDir"),dir) ||
       strcmp(option(args,"-cp"),"Test jar") || strcmp(option(args,"--accessToken"),"test")) return false;
    if(calls==1) return !strcmp(option(args,"--version"),"1.8") &&
        option(args,"--userProperties") && !option(args,"--clientId");
    return !strcmp(option(args,"--version"),"26.4") && !option(args,"--userProperties") &&
        !strcmp(option(args,"--clientId"),"client") && !strcmp(option(args,"--xuid"),"1234");
}
int main(void) {
    CHECK(SDL_Init(0));
    SDL_strlcpy(prefs.field[MEMORY],"4096",1024);
    SDL_strlcpy(prefs.field[WIDTH_PX],"1440",1024);
    SDL_strlcpy(prefs.field[HEIGHT_PX],"900",1024);
    SDL_strlcpy(prefs.field[WRAPPER],"\"test wrapper\"",1024);
    SDL_strlcpy(prefs.field[JVM],"-Dtest=\"two words\"",1024);
    SDL_strlcpy(prefs.field[GAME_ARGS],"--test \"extra argument\"",1024);
    Installation g={.version="1.8",.instance="Test instance",.classpath="Test jar",.java="java",.natives="test-natives"};
    Account a={.name="Test",.id="id",.client_id="client",.xuid="1234",.token="test",.expires=UINT64_MAX};
    CHECK(!launch(&g,&a,inspect));
    SDL_SetAtomicInt(&g.cancel,1);
    CHECK(prepare_game(&g)!=0 && g.error && SDL_GetAtomicInt(&g.done));
    g.error=NULL;
    CHECK(!launch(&g,&a,inspect));
    SDL_SetAtomicInt(&g.cancel,0);
    CHECK(launch(&g,&a,inspect));
    g.version="26.4";
    CHECK(launch(&g,&a,inspect));
    a.expires=0;
    CHECK(!launch(&g,&a,inspect) && calls==2);
    SDL_strlcpy(data_root,"test-natives/",sizeof data_root);
    CHECK(!start_game(&g,&a));
    char *result=SDL_LoadFile("test-natives/launch-26.4.txt",NULL);
    CHECK(result && !strcmp(result,"Minecraft 26.4 | start failed | code 1\n"));
    SDL_free(result);
    SDL_Quit();
    return 0;
}
