#include "../src/inventory.h"
#include <stdio.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"Failed at %d: %s\n",__LINE__,#x); return 1; } } while(0)
static bool complete(void) {
    Uint64 limit=SDL_GetTicks()+5000;
    while(task && SDL_GetTicks()<limit) { SDL_Delay(5); check_inventory(NULL); }
    return task==IDLE;
}
int main(void) {
    CHECK(SDL_Init(0));
    SDL_strlcpy(data_root,"inventory-fixture/",sizeof data_root);
    CHECK(SDL_CreateDirectory("inventory-fixture/assets"));
    CHECK(SDL_CreateDirectory("inventory-fixture/instances/world"));
    CHECK(SDL_CreateDirectory("inventory-fixture/runtime/test/bin"));
    CHECK(SDL_SaveFile("inventory-fixture/assets/blob.42.part","test",4));
    CHECK(SDL_SaveFile("inventory-fixture/assets/keep.part","test",4));
    CHECK(SDL_SaveFile("inventory-fixture/instances/world/save.42.part","world",5));
    const char *release="JAVA_VERSION=\"25.0.1\"\nIMPLEMENTOR=\"Test Java\"\n";
    CHECK(SDL_SaveFile("inventory-fixture/runtime/test/release",release,SDL_strlen(release)));
#ifdef _WIN32
    CHECK(SDL_SaveFile("inventory-fixture/runtime/test/bin/javaw.exe","fixture",7));
#else
    CHECK(SDL_SaveFile("inventory-fixture/runtime/test/bin/java","fixture",7));
#endif
    scan(REFRESH,&prefs);
    CHECK(complete() && inventory.count>0);
    CHECK(inventory.items[0].major==25 && !SDL_strcmp(inventory.items[0].vendor,"Test Java"));
    scan(STORAGE,&prefs);
    CHECK(complete() && inventory.unused==4 && inventory.bytes[0]==8 && inventory.bytes[3]==5);
    scan(CLEAN,&prefs);
    CHECK(complete() && !inventory.unused && inventory.removed==1);
    CHECK(SDL_GetPathInfo("inventory-fixture/instances/world/save.42.part",NULL));
    CHECK(SDL_GetPathInfo("inventory-fixture/assets/keep.part",NULL));
    SDL_Quit();
    return 0;
}
