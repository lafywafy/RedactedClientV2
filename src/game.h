#pragma once
#include "auth.h"

typedef enum { PREPARING, LIBRARIES, ASSETS, JAVA, STARTING } InstallStage;
typedef struct {
    const char *version;
    char instance_id[40],game_version[32],main_class[160],loader_args[2048];
    char forge_installer[1200],client_jar[1200],libraries[1200];
    int java_major;
    char server[260];
    bool runtime_only;
    char java_home[1024];
    SDL_AtomicInt cancel,done,stage,count,total;
    const char *error;
    char instance[1024],java[1024],assets[1024],natives[1024],logging[1024];
    char classpath[30000],index[32];
} Installation;

int SDLCALL prepare_game(void *data);
bool valid_server_address(const char *address);
bool start_game(Installation *game,const Account *account);
void poll_game(SDL_Window *window);
bool game_running(void);
void restore_gpu(void);
SDL_Process *run_hook(const char *command);
