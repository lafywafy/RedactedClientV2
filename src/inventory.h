#pragma once
#include "settings.h"
#include "game.h"
typedef struct { char home[1024],version[80],vendor[80]; int major; } Runtime;
typedef struct { Runtime items[128]; int count; Uint64 bytes[5],unused; int leftovers,removed; } Inventory;
extern Inventory inventory;
bool ordinary(const char *path);
enum { IDLE, REFRESH, DETECT, STORAGE, CLEAN, JAVA8, JAVA25 };
extern int task;
extern Installation job;
void scan(int action,const Preferences *p);
void add_home(Inventory *inv,const char *home);
void check_inventory(SDL_Window *w);
void stop_scan(void);
