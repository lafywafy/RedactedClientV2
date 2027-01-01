#pragma once
#include <SDL3/SDL.h>

enum { FABRIC, FORGE, NEOFORGE, QUILT, LOADER_COUNT };
extern const char *const loader_names[LOADER_COUNT];
enum { LIST_GAMES, FIND_PROJECTS, LIST_RELEASES, CHECK_MODS, INSTALL_INSTANCE, ADD_MODS, DELETE_PROFILE };
enum { MAX_MODS=128, MAX_RESULTS=512 };

typedef struct {
    char id[64],name[120],file[64],game[32];
    char author[88],summary[280],icon_url[512];
    double downloads;
    int loader;
} Project;

typedef struct {
    char name[120],query[120],game[32];
    int loader,count,offset;
    bool pack;
    Project mods[MAX_MODS],release;
} InstancePlan;

typedef struct {
    InstancePlan plan;
    int action,count,dependencies,unavailable;
    bool more;
    Project results[MAX_RESULTS];
    SDL_Surface *icons[10];
    char target[40];
    char error[256],folder[1200],build[64];
    SDL_AtomicInt cancel,done,current,total,percent;
} CatalogJob;
typedef struct {
    char name[192],id[96],version[96];
    SDL_Surface *icon;
} ModInfo;
void read_mod_info(const char *path,ModInfo *info);
int SDLCALL run_catalog(void *data);
bool managed_directory(const char *id,bool create);
void free_catalog_icons(void);
