#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>
#endif
#include "game.h"
#include <string.h>
#include "launch_options.inc"

// Never serialize the Minecraft session to an argument file or a log.
#ifdef _WIN32
static HANDLE child;
static bool spawn_game(const char *dir,const char *const *args) {
    // All argument values here are plain paths, identifiers and flags.
    // Reject quotes and trailing backslashes instead of interpreting them.
    wchar_t *line=SDL_calloc(32768,sizeof(wchar_t));
    if(!line) return false;
    wchar_t cwd[1024];
    int used=0;
    bool ok=false;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,dir,-1,cwd,1024)) goto end;
    for(int i=0;args[i];i++) {
        const char *arg=args[i];
        if(used>32762 || strpbrk(arg,"\"\r\n") || (*arg && arg[strlen(arg)-1]=='\\')) goto end;
        if(i) line[used++]=' ';
        line[used++]='"';
        int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,arg,-1,line+used,32767-used);
        if(!n) goto end;
        used+=n-1;
        line[used++]='"';
    }
    STARTUPINFOW startup={0};
    startup.cb=sizeof startup;
    PROCESS_INFORMATION process={0};
    wchar_t *env=*prefs.field[ENV_VARS]?game_environment():NULL;
    if(!env && *prefs.field[ENV_VARS]) goto end;
    if(CreateProcessW(NULL,line,NULL,NULL,FALSE,CREATE_NO_WINDOW|CREATE_UNICODE_ENVIRONMENT,env,cwd,&startup,&process)) {
        CloseHandle(process.hThread);
        child=process.hProcess;
        ok=true;
    }
    SDL_free(env);
end:
    SecureZeroMemory(line,32768*sizeof(wchar_t));
    SDL_free(line);
    return ok;
}
#else
static pid_t child;
static bool spawn_game(const char *dir,const char *const *args) {
    pid_t pid=fork();
    if(pid<0) return false;
    if(pid==0) {
        if(chdir(dir)) _exit(126);
        int fd=open("/dev/null",O_RDWR);
        if(fd<0) _exit(126);
        for(int i=0;i<3;i++) dup2(fd,i);
        if(fd>2) close(fd);
        char input[1024]; SDL_strlcpy(input,prefs.field[ENV_VARS],sizeof input);
        const char *vars[129]; int count=0;
        if(!split_args(input,vars,&count,128)) _exit(126);
        for(int i=0;i<count;i++) if(putenv((char*)vars[i])) _exit(126);
        execvp(args[0],(char *const *)args);
        _exit(127);
    }
    child=pid;
    return true;
}
#endif

bool game_running(void) { return child!=0; }

// Only record known version labels, an outcome and a numeric status. Java
// output and command lines may contain account data or user-supplied secrets.
static char running_version[32],running_folder[64];
static void record_outcome(const char *version,const char *event,Uint32 code) {
    if(!*data_root || !version || (strcmp(version,"1.8") && strcmp(version,"26.4"))) return;
    char path[1100],line[120];
    SDL_snprintf(path,sizeof path,"%slaunch-%s.txt",data_root,version);
    int n=SDL_snprintf(line,sizeof line,"Minecraft %s | %s | code %u\n",version,event,(unsigned)code);
    if(n>0 && n<(int)sizeof line) SDL_SaveFile(path,line,n);
}

void poll_game(SDL_Window *window) {
    if(!child) return;
#ifdef _WIN32
    if(gpu_key && SDL_GetTicks()>=restore_at) restore_gpu();
    if(WaitForSingleObject(child,0)!=WAIT_OBJECT_0) return;
    DWORD code=1;
    GetExitCodeProcess(child,&code);
    CloseHandle(child);
#else
    int code=0;
    pid_t done=waitpid(child,&code,WNOHANG);
    if(!done || (done<0 && errno==EINTR)) return;
    code=done<0?1:WIFEXITED(code)?WEXITSTATUS(code):128+WTERMSIG(code);
#endif
    record_outcome(running_version,"exited",(Uint32)code);
    child=0;
    restore_gpu();
    if(*post_command) {
        SDL_Process *p=run_hook(post_command);
        if(p) SDL_DestroyProcess(p);
        post_command[0]=0;
    }
    if(code) {
        char message[200];
        SDL_snprintf(message,sizeof message,"Minecraft %s exited with code %u. Check instances/%s/logs/latest.log in the V2 folder.",
                     running_version,(unsigned)code,running_folder);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Minecraft stopped",message,window);
    }
}

// A Java Edition hostname or IPv4 address, optionally followed by a decimal port.
bool valid_server_address(const char *address) {
    const char *p=address;
    int label=0;
    for(;*p && *p!=':';p++) {
        if(*p=='.') {
            if(!label || p[-1]=='-') return false;
            label=0;
        } else {
            if(!SDL_isalnum((unsigned char)*p) && !(*p=='-' && label)) return false;
            if(++label>63) return false;
        }
    }
    if(!label || p[-1]=='-' || p-address>253) return false;
    if(!*p) return true;
    int port=0;
    const char *digits=++p;
    for(;*p;p++) {
        if(*p<'0' || *p>'9' || p-digits>=5) return false;
        port=port*10+(*p-'0');
    }
    return port>0 && port<=65535;
}

typedef bool (*Spawn)(const char *,const char *const *);
static bool launch(Installation *g,const Account *a,Spawn spawn) {
    if(child || !a->token || !*a->token || !*a->name || !*a->id || !*a->client_id ||
       SDL_GetTicks()>=a->expires || g->error || !SDL_GetAtomicInt(&g->done) ||
       SDL_GetAtomicInt(&g->cancel) || !*g->classpath) return false;
    bool custom=*g->instance_id!=0;
    bool legacy=custom?g->java_major==8:!strcmp(g->version,"1.8");
    if(custom && !*g->main_class) return false;
    if(!custom && !legacy && strcmp(g->version,"26.4")) return false;
    char paths[6][1200],options[6][1250];
    const char *keys[]={"java.io.tmpdir","java.library.path","jna.tmpdir",
                       "org.lwjgl.system.SharedLibraryExtractPath","io.netty.native.workdir","log4j.configurationFile"};
    const char *suffix[]={"/tmp",legacy?"":"/java","/jna","/lwjgl","/netty"};
    char heap[32],wrapper[1024],jvm[1024],game[1024];
    SDL_strlcpy(wrapper,prefs.field[WRAPPER],sizeof wrapper);
    SDL_strlcpy(jvm,prefs.field[JVM],sizeof jvm);
    SDL_strlcpy(game,prefs.field[GAME_ARGS],sizeof game);
    SDL_snprintf(heap,sizeof heap,"-Xmx%dM",*prefs.field[MEMORY]?SDL_atoi(prefs.field[MEMORY]):2048);
    const char *args[256]={0}; int n=0;
    if(!split_args(wrapper,args,&n,32)) return false;
    args[n++]=g->java; args[n++]=heap;
    args[n++]="-Dminecraft.launcher.brand=Redacted Client";
    args[n++]="-Dminecraft.launcher.version=2";
    args[n++]="-Dlog4j2.formatMsgNoLookups=true";
    if(!split_args(jvm,args,&n,128)) return false;
    for(int i=0;i<6;i++) {
        if(i==5) SDL_strlcpy(paths[i],g->logging,sizeof paths[i]);
        else {
            SDL_snprintf(paths[i],sizeof paths[i],"%s%s",g->natives,suffix[i]);
            if(!SDL_CreateDirectory(paths[i])) return false;
        }
        SDL_snprintf(options[i],sizeof options[i],"-D%s=%s",keys[i],paths[i]);
        args[n++]=options[i];
    }
#ifdef __APPLE__
    args[n++]="-XstartOnFirstThread";
#endif
    if(custom?g->java_major>=25:!legacy) {
        args[n++]="-XX:StackShadowPages=32";
        args[n++]="--enable-native-access=ALL-UNNAMED";
        args[n++]="--add-exports";
        args[n++]="java.base/jdk.internal.misc=ALL-UNNAMED";
    }
    char forge[3][1280];
    if(*g->forge_installer) {
        SDL_snprintf(forge[0],sizeof forge[0],"-Dforgewrapper.librariesDir=%s",g->libraries);
        SDL_snprintf(forge[1],sizeof forge[1],"-Dforgewrapper.installer=%s",g->forge_installer);
        SDL_snprintf(forge[2],sizeof forge[2],"-Dforgewrapper.minecraft=%s",g->client_jar);
        for(int i=0;i<3;i++) args[n++]=forge[i];
    }
    args[n++]="-cp"; args[n++]=g->classpath;
    args[n++]=custom?g->main_class:"net.minecraft.client.main.Main";
    args[n++]="--username"; args[n++]=a->name;
    args[n++]="--version"; args[n++]=g->version;
    args[n++]="--gameDir"; args[n++]=g->instance;
    args[n++]="--assetsDir"; args[n++]=g->assets;
    args[n++]="--assetIndex"; args[n++]=g->index;
    args[n++]="--uuid"; args[n++]=a->id;
    args[n++]="--accessToken"; args[n++]=a->token;
    if(legacy) {
        args[n++]="--userProperties"; args[n++]="{}";
        args[n++]="--userType"; args[n++]="msa";
    } else {
        args[n++]="--clientId"; args[n++]=a->client_id;
        args[n++]="--xuid"; args[n++]=a->xuid;
        args[n++]="--versionType"; args[n++]="release";
    }
    if(prefs.fullscreen) args[n++]="--fullscreen";
    if(*prefs.field[WIDTH_PX] && *prefs.field[HEIGHT_PX]) {
        args[n++]="--width"; args[n++]=prefs.field[WIDTH_PX];
        args[n++]="--height"; args[n++]=prefs.field[HEIGHT_PX];
    }
    char host[sizeof g->server];
    if(*g->server) {
        if(!valid_server_address(g->server)) return false;
        if(legacy) {
            SDL_strlcpy(host,g->server,sizeof host);
            char *port=strchr(host,':');
            if(port) *port++=0;
            args[n++]="--server"; args[n++]=host;
            args[n++]="--port"; args[n++]=port?port:"25565";
        } else {
            args[n++]="--quickPlayMultiplayer"; args[n++]=g->server;
        }
    }
    char loader[sizeof g->loader_args];
    SDL_strlcpy(loader,g->loader_args,sizeof loader);
    if(custom && !split_args(loader,args,&n,255)) return false;
    if(!split_args(game,args,&n,255)) return false;
    return spawn(g->instance,args);
}

bool start_game(Installation *g,const Account *a) {
    if(child) return false;
#ifdef _WIN32
    apply_gpu(g->java);
#endif
    if(!launch(g,a,spawn_game)) {
        restore_gpu();
        record_outcome(g->version,"start failed",1);
        return false;
    }
    SDL_strlcpy(running_version,g->version,sizeof running_version);
    if(*g->instance_id) SDL_snprintf(running_folder,sizeof running_folder,"%s/.minecraft",g->instance_id);
    else SDL_strlcpy(running_folder,g->version,sizeof running_folder);
    record_outcome(running_version,"started",0);
    SDL_strlcpy(post_command,prefs.field[POST],sizeof post_command);
    return true;
}
