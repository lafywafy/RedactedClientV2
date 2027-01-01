#include "game.h"
#include "../vendor/cJSON.h"
#include <curl/curl.h>
#include <openssl/sha.h>
#include <zlib.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#define META "https://piston-meta.mojang.com/v1/packages/"
// Package hashes pin the official release and runtime descriptors.
#define OBJECTS "https://resources.download.minecraft.net/"
#define get cJSON_GetObjectItemCaseSensitive
#define fmt(buf,...) (SDL_snprintf(buf,sizeof(buf),__VA_ARGS__)<(int)sizeof(buf))
#ifdef _WIN32
#define OS "windows"
#define RUNTIME8 "windows-x64"
#define SEP ";"
#define JAVA_BIN "bin/javaw.exe"
#define J8 "03828bb8455f3cef94869286a0d941dd16933239"
#if defined(_M_ARM64) || defined(__aarch64__)
#define RUNTIME25 "windows-arm64"
#define J25 "f2d67b7ee2979a99a7310a9fb262dfb915931b14"
#else
#define RUNTIME25 "windows-x64"
#define J25 "d441e0e6d05f3cb87d3c522fa257734ea3c4260c"
#endif
#elif defined(__APPLE__)
#define OS "osx"
#define RUNTIME8 "mac-os"
#define SEP ":"
#define JAVA_BIN "jre.bundle/Contents/Home/bin/java"
#define J8 "78e31aa15b3f437f37263351436f63e0a96e0067"
#if defined(__aarch64__)
#define RUNTIME25 "mac-os-arm64"
#define J25 "301755f826e8af5019e57e3b64d153b663974026"
#else
#define RUNTIME25 "mac-os"
#define J25 "fdbe6928a1424383da964f780f55b8585e39ecad"
#endif
#else
#define OS "linux"
#define RUNTIME8 "linux"
#define RUNTIME25 "linux"
#define SEP ":"
#define JAVA_BIN "bin/java"
#define J8 "c529f68a6febc042e71835a579f44d55a3717c46"
#define J25 "1542ae0944a9b62cf4333cb1b70df183f8296953"
#endif

typedef struct {
    Installation *game;
    char root[1024],old[1024],cache[1024];
    CURL *curl;
} Setup;

static const char *str(cJSON *o,const char *key) {
    const char *s=cJSON_GetStringValue(get(o,key));
    return s?s:"";
}
static bool safe(const char *s) {
    return *s && *s!='/' && !strstr(s,"..") && !strpbrk(s,"\\:\r\n;");
}
static bool digest(const char *s) {
    return strlen(s)==40 && strspn(s,"0123456789abcdef")==40;
}
static bool verified(const char *path,const char *hash) {
    SDL_IOStream *file=SDL_IOFromFile(path,"rb");
    if(!file) return false;
    SHA_CTX ctx;
    SHA1_Init(&ctx);
    Uint8 buf[65536],sum[20];
    size_t n;
    while((n=SDL_ReadIO(file,buf,sizeof buf))) SHA1_Update(&ctx,buf,n);
    bool ok=SDL_GetIOStatus(file)==SDL_IO_STATUS_EOF;
    SDL_CloseIO(file);
    SHA1_Final(sum,&ctx);
    const char *hex="0123456789abcdef";
    for(int i=0;i<20;i++)
        if(hash[2*i]!=hex[sum[i]>>4] || hash[2*i+1]!=hex[sum[i]&15]) return false;
    return ok;
}
static int canceled(void *p,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d) {
    (void)a;(void)b;(void)c;(void)d;
    return SDL_GetAtomicInt(&((Installation *)p)->cancel);
}
static size_t write_file(char *p,size_t size,size_t n,void *out) {
    return SDL_WriteIO(out,p,size*n);
}
static CURL *connection(Installation *game) {
    CURL *curl=curl_easy_init();
    if(!curl) return NULL;
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_FAILONERROR,1L);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,15L);
    curl_easy_setopt(curl,CURLOPT_LOW_SPEED_LIMIT,128L);
    curl_easy_setopt(curl,CURLOPT_LOW_SPEED_TIME,30L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,write_file);
    curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,canceled);
    curl_easy_setopt(curl,CURLOPT_XFERINFODATA,game);
#ifdef _WIN32
    curl_easy_setopt(curl,CURLOPT_SSL_OPTIONS,(long)CURLSSLOPT_NATIVE_CA);
#endif
    return curl;
}
static bool parent_dir(const char *path) {
    char dir[1200];
    if(!fmt(dir,"%s",path)) return false;
    char *slash=strrchr(dir,'/');
    if(!slash) return false;
    *slash=0;
    return SDL_CreateDirectory(dir);
}

// Each manifest is pinned or verified by its parent. Never promote partial files.
static bool fetch(Installation *g,CURL *curl,const char *path,const char *prior,
                  const char *url,const char *hash) {
    if(SDL_GetAtomicInt(&g->cancel) || !digest(hash)) return false;
    if(verified(path,hash)) return true;
    char tmp[1200];
    if(!parent_dir(path) || !fmt(tmp,"%s.%llu.part",path,(unsigned long long)SDL_GetCurrentThreadID())) return false;
    bool ok=prior && SDL_CopyFile(prior,tmp) && verified(tmp,hash);
    if(!ok && curl && !strncmp(url,"https://",8)) {
        curl_easy_setopt(curl,CURLOPT_URL,url);
        for(int attempt=0;attempt<3 && !SDL_GetAtomicInt(&g->cancel);attempt++) {
            SDL_IOStream *out=SDL_IOFromFile(tmp,"wb");
            if(!out) break;
            curl_easy_setopt(curl,CURLOPT_WRITEDATA,out);
            CURLcode rc=curl_easy_perform(curl);
            if(SDL_CloseIO(out) && rc==CURLE_OK && verified(tmp,hash)) { ok=true; break; }
            if(attempt<2) SDL_Delay(200*(attempt+1));
        }
    }
    if(ok && SDL_RenamePath(tmp,path)) return true;
    SDL_RemovePath(tmp);
    return verified(path,hash);
}

static cJSON *read_json(const char *path) {
    char *data=SDL_LoadFile(path,NULL);
    cJSON *result=data?cJSON_Parse(data):NULL;
    SDL_free(data);
    return result;
}
static void stage(Installation *g,InstallStage step,int total) {
    SDL_SetAtomicInt(&g->count,0);
    SDL_SetAtomicInt(&g->total,total);
    SDL_SetAtomicInt(&g->stage,step);
}

static bool allowed(cJSON *library) {
    cJSON *rules=get(library,"rules"),*rule;
    bool allow=!rules;
    cJSON_ArrayForEach(rule,rules) {
        const char *os=str(get(rule,"os"),"name");
        if(!*os || !strcmp(os,OS)) allow=!strcmp(str(rule,"action"),"allow");
    }
    const char *name=str(library,"name");
#if defined(__aarch64__) || defined(_M_ARM64)
    if(!get(lib,"natives") && strstr(name,":natives-") && !strstr(name,"arm64")) return false;
    if(strstr(name,"-x86_64")) return false;
#else
    if(strstr(name,"-arm64") || strstr(name,"-aarch_64") || strstr(name,"-arm32")) return false;
#endif
    return allow;
}

static Uint16 le16(const Uint8 *p) {return p[0]|(p[1]<<8);}
static Uint32 le32(const Uint8 *p) {return le16(p)|((Uint32)le16(p+2)<<16);}

// Legacy classifiers contain flat platform libraries. Never expand arbitrary ZIP paths.
static bool natives(const char *jar,const char *dir) {
    size_t size=0;
    Uint8 *bytes=SDL_LoadFile(jar,&size);
    bool ok=false;
    int found=0;
    if(!bytes || size<22 || le32(bytes+size-22)!=0x06054b50) goto end;
    size_t off=le32(bytes+size-6);
    for(int i=0;i<le16(bytes+size-12);i++) {
        if(off+46>size) goto end;
        Uint8 *p=bytes+off;
        if(le32(p)!=0x02014b50) goto end;
        Uint16 n=le16(p+28);
        off+=46+n+le16(p+30)+le16(p+32);
        if(off>size) goto end;
        if(!n || n>=128 || memchr(p+46,'/',n)) continue;
        char name[128],path[1200];
        memcpy(name,p+46,n); name[n]=0;
        const char *ext=strrchr(name,'.');
        if(!ext || (strcmp(ext,".dll") && strcmp(ext,".so") && strcmp(ext,".dylib") && strcmp(ext,".jnilib"))) continue;
        if(!safe(name) || !fmt(path,"%s/%s",dir,name)) goto end;
        size_t local=le32(p+42),raw=le32(p+24),packed=le32(p+20);
        if(local+30>size || le32(bytes+local)!=0x04034b50 || raw>33554432) goto end;
        local+=30+le16(bytes+local+26)+le16(bytes+local+28);
        if(local+packed>size) goto end;
        Uint8 *data=SDL_malloc(raw);
        if(!data) goto end;
        bool good=false;
        if(le16(p+10)==0 && packed==raw) {memcpy(data,bytes+local,raw); good=true;}
        if(le16(p+10)==8) {
            z_stream zip={0};
            zip.next_in=bytes+local; zip.avail_in=(uInt)packed;
            zip.next_out=data; zip.avail_out=(uInt)raw;
            if(inflateInit2(&zip,-MAX_WBITS)==Z_OK) {
                good=inflate(&zip,Z_FINISH)==Z_STREAM_END && zip.total_out==raw;
                inflateEnd(&zip);
            }
        }
        good=good && crc32(0,data,(uInt)raw)==le32(p+16) && SDL_SaveFile(path,data,raw);
        SDL_free(data);
        if(!good) goto end;
        found++;
    }
    ok=found>0;
end:
    SDL_free(bytes);
    return ok;
}

static bool append_cp(Installation *g,const char *path) {
    if(strchr(path,SEP[0])) return false;
    if(*g->classpath) SDL_strlcat(g->classpath,SEP,sizeof g->classpath);
    return SDL_strlcat(g->classpath,path,sizeof g->classpath)<sizeof g->classpath;
}

static bool install_libraries(Setup *s,cJSON *version) {
    Installation *g=s->game;
    cJSON *libs=get(version,"libraries"),*lib;
    stage(g,LIBRARIES,cJSON_GetArraySize(libs));
    cJSON_ArrayForEach(lib,libs) {
        SDL_AddAtomicInt(&g->count,1);
        if(!allowed(lib)) continue;
        cJSON *downloads=get(lib,"downloads");
        const char *key=str(get(lib,"natives"),OS);
        const char *classifier=strstr(key,"${arch}")?"natives-windows-64":key;
        cJSON *native=get(get(downloads,"classifiers"),classifier);
        if(*key && !native) return false;
        cJSON *items[]={get(downloads,"artifact"),native};
        for(int i=0;i<2;i++) {
            if(!items[i]) continue;
            const char *rel=str(items[i],"path");
            char path[1200],prior[1200];
            if(!safe(rel) || !fmt(path,"%s/libraries/%s",s->root,rel) ||
               !fmt(prior,"%s/libraries/%s",s->cache,rel) ||
               !fetch(g,s->curl,path,prior,str(items[i],"url"),str(items[i],"sha1"))) return false;
            if(i==0 ? !append_cp(g,path) : !natives(path,g->natives)) return false;
        }
    }
    return *g->classpath!=0;
}

typedef struct {
    Setup *setup;
    const char *runtime;
    cJSON *next;
    SDL_Mutex *lock;
    SDL_AtomicInt failed;
} Batch;

static int SDLCALL transfer(void *data) {
    Batch *batch=data;
    Setup *s=batch->setup;
    Installation *g=s->game;
    CURL *curl=connection(g);
    while(!SDL_GetAtomicInt(&batch->failed) && !SDL_GetAtomicInt(&g->cancel)) {
        SDL_LockMutex(batch->lock);
        cJSON *item=batch->next;
        if(item) batch->next=item->next;
        SDL_UnlockMutex(batch->lock);
        if(!item) break;
        char path[1200],prior[1200],url[256];
        bool ok=false;
        if(batch->runtime) {
            const char *rel=item->string,*type=str(item,"type");
            cJSON *raw=get(get(item,"downloads"),"raw");
            if(safe(rel) && fmt(path,"%s/%s/%s",s->root,batch->runtime,rel) &&
               fmt(prior,"%s/%s/%s",s->old,batch->runtime,rel)) {
                if(!strcmp(type,"directory")) ok=SDL_CreateDirectory(path);
                if(!strcmp(type,"file")) {
                    ok=fetch(g,curl,path,prior,str(raw,"url"),str(raw,"sha1"));
#ifndef _WIN32
                    if(ok && cJSON_IsTrue(get(item,"executable"))) ok=chmod(path,0755)==0;
#endif
                }
#ifndef _WIN32
                if(!strcmp(type,"link")) {
                    const char *target=str(item,"target");
                    char existing[1024];
                    ssize_t n=readlink(path,existing,sizeof existing);
                    ok=target[0]!='/' && parent_dir(path) && ((n>=0 && (size_t)n==strlen(target) &&
                       !memcmp(existing,target,n)) || symlink(target,path)==0);
                }
#endif
            }
        } else {
            const char *hash=str(item,"hash");
            ok=digest(hash) && fmt(path,"%s/objects/%.2s/%s",g->assets,hash,hash) &&
               fmt(prior,"%s/assets/objects/%.2s/%s",s->cache,hash,hash) &&
               fmt(url,OBJECTS "%.2s/%s",hash,hash) && fetch(g,curl,path,prior,url,hash);
        }
        if(!ok) SDL_SetAtomicInt(&batch->failed,1);
        else SDL_AddAtomicInt(&g->count,1);
    }
    if(curl) curl_easy_cleanup(curl);
    return 0;
}
static bool batch_files(Setup *s,cJSON *files,const char *runtime) {
    if(!cJSON_IsObject(files) || !files->child) return false;
    stage(s->game,runtime?JAVA:ASSETS,cJSON_GetArraySize(files));
    Batch batch={.setup=s,.runtime=runtime,.next=files->child,.lock=SDL_CreateMutex()};
    if(!batch.lock) return false;
    SDL_Thread *threads[5];
    for(int i=0;i<5;i++) threads[i]=SDL_CreateThread(transfer,"Content download",&batch);
    transfer(&batch);
    for(int i=0;i<5;i++) if(threads[i]) SDL_WaitThread(threads[i],NULL);
    SDL_DestroyMutex(batch.lock);
    return !SDL_GetAtomicInt(&batch.failed) && !SDL_GetAtomicInt(&s->game->cancel);
}

static bool java_home(Installation *g,const char *home,bool legacy) {
    if(!home || !*home) return false;
#ifdef _WIN32
    if(strlen(home)<3 || home[1]!=':' || !strchr("/\\",home[2])) return false;
    const char *bin="bin/javaw.exe";
#else
    if(home[0]!='/') return false;
    const char *bin="bin/java";
#endif
    char path[1100];
    if(!fmt(path,"%s/release",home)) return false;
    char *release=SDL_LoadFile(path,NULL);
    if(!release) return false;
    bool ok=strstr(release,legacy?"JAVA_VERSION=\"1.8.":"JAVA_VERSION=\"25.")!=NULL || (!legacy && strstr(release,"JAVA_VERSION=\"25\""));
    SDL_free(release);
    return ok && fmt(g->java,"%s/%s",home,bin) && SDL_GetPathInfo(g->java,NULL);
}
static bool install_java(Setup *s,bool legacy) {
    Installation *g=s->game;
    const char *custom=g->runtime_only?"managed":*g->java_home?g->java_home:SDL_getenv(legacy?"REDACTED_JAVA_8":"REDACTED_JAVA_25");
    if(custom && *custom && strcmp(custom,"managed")) return java_home(g,custom,legacy);
    if(!custom || !*custom) {
        if(java_home(g,SDL_getenv(legacy?"JAVA8_HOME":"JAVA25_HOME"),legacy) ||
           java_home(g,SDL_getenv("JAVA_HOME"),legacy)) return true;
    }
    const char *hash=legacy?J8:J25;
    char path[1200],url[256],runtime[128];
    (void)fmt(runtime,"runtime/%s/%s",legacy?RUNTIME8:RUNTIME25,legacy?"jre-legacy":"java-runtime-epsilon");
    (void)fmt(url,META "%s/manifest.json",hash);
    if(!fmt(path,"%s/%s.json",s->root,runtime) || !fetch(g,s->curl,path,NULL,url,hash)) return false;
    cJSON *manifest=read_json(path);
    bool ok=batch_files(s,get(manifest,"files"),runtime);
    cJSON_Delete(manifest);
    return ok && fmt(g->java,"%s/%s/" JAVA_BIN,s->root,runtime) && SDL_GetPathInfo(g->java,NULL);
}

#include "modded.inc"

static const char *install(Setup *s) {
    Installation *g=s->game;
    const char *v=g->version;
    bool legacy=!strcmp(v,"1.8");
    if(SDL_GetAtomicInt(&g->cancel)) return "Launch canceled.";
    bool custom=*g->instance_id!=0;
    if(custom) {
        if(strlen(g->instance_id)!=29 || strncmp(g->instance_id,"user-",5) ||
           strspn(g->instance_id+5,"0123456789abcdef")!=24 || !safe(v) || strspn(v,"0123456789.")!=strlen(v))
            return "Invalid instance profile.";
    } else if(!legacy && strcmp(v,"26.4")) return "Unknown Minecraft version.";
    char *root=SDL_GetPrefPath(NULL,"Redacted Client V2");
    if(!root) return "Cannot open the application data directory.";
    size_t n=strlen(root);
    for(size_t i=0;i<n;i++) if(root[i]=='\\') root[i]='/';
    if(n && root[n-1]=='/') root[n-1]=0;
    bool ok=fmt(s->root,"%s",root);
    SDL_free(root);
    if(!ok) return "Application data path too long.";
    char *last=strrchr(s->root,'/');
    if(!last || !fmt(s->old,"%.*s/Redacted Client",(int)(last-s->root),s->root) ||
       !fmt(s->cache,"%s/instances/%s",s->old,v) ||
       !fmt(g->instance,"%s/instances/%s%s",s->root,custom?g->instance_id:v,custom?"/.minecraft":"") ||
       !fmt(g->assets,"%s/assets",s->root) || !fmt(g->natives,"%s/natives",g->instance) ||
       !SDL_CreateDirectory(g->natives)) return "Cannot create the instance directory.";
    if(g->runtime_only) return install_java(s,legacy)?NULL:"Java installation failed.";
    const char *hash=legacy?"9eb165eef46294062d8698c8a78e8ac914949e7a":"939140a66838424aa7b3e2e2457bdfba2577f29c";
    char url[256],path[1200],prior[1200];
    (void)fmt(url,META "%s/%s.json",hash,v);
    (void)fmt(path,"%s/versions/%s/%s.json",g->instance,v,v);
    (void)fmt(prior,"%s/versions/%s/%s.json",s->cache,v,v);
    bool ready=custom?release_manifest(s,path,prior):fetch(g,s->curl,path,prior,url,hash);
    if(!ready) return "Could not verify the version manifest.";
    cJSON *version=read_json(path),*index=NULL;
    const char *error="Unexpected Minecraft version manifest.";
    if(strcmp(str(version,"id"),v) || strcmp(str(version,"mainClass"),"net.minecraft.client.main.Main")) goto end;
    if(custom) {
        cJSON *major=get(get(version,"javaVersion"),"majorVersion");
        g->java_major=cJSON_IsNumber(major)?major->valueint:8;
        error="Could not verify the mod loader or its libraries. Check your connection and instance profile.";
        if(!prepare_loader(s)) goto end;
    }
    error="Could not install Minecraft libraries or natives. Close any running instance and retry.";
    if(!install_libraries(s,version)) goto end;
    cJSON *client=get(get(version,"downloads"),"client");
    (void)fmt(path,"%s/versions/%s/%s.jar",g->instance,v,v);
    (void)fmt(prior,"%s/versions/%s/%s.jar",s->cache,v,v);
    error="Could not verify the Minecraft client.";
    if(!fetch(g,s->curl,path,prior,str(client,"url"),str(client,"sha1")) ||
       !fmt(g->client_jar,"%s",path) || !append_cp(g,path)) goto end;
    cJSON *log=get(get(get(version,"logging"),"client"),"file");
    const char *filename=str(log,"id");
    error="Could not verify Mojang's logging configuration.";
    if(!safe(filename) || !fmt(g->logging,"%s/log_configs/%s",g->assets,filename) ||
       !fmt(prior,"%s/assets/log_configs/%s",s->cache,filename) ||
       !fetch(g,s->curl,g->logging,prior,str(log,"url"),str(log,"sha1"))) goto end;
    cJSON *assets=get(version,"assetIndex");
    error="Could not verify the asset index.";
    if(!fmt(g->index,"%s",str(assets,"id")) || !safe(g->index)) goto end;
    (void)fmt(path,"%s/indexes/%s.json",g->assets,g->index);
    (void)fmt(prior,"%s/assets/indexes/%s.json",s->cache,g->index);
    if(!fetch(g,s->curl,path,prior,str(assets,"url"),str(assets,"sha1"))) goto end;
    index=read_json(path);
    error="Could not verify game assets. Check disk space and your connection.";
    if(!batch_files(s,get(index,"objects"),NULL)) goto end;
    stage(g,JAVA,0);
    error=legacy?"Java 8 installation failed. Check REDACTED_JAVA_8 or your connection.":
                 "Java 25 installation failed. Check REDACTED_JAVA_25 or your connection.";
    if(custom) {
        error="Could not verify the Java runtime required by this instance.";
        if(!runtime_for_release(s,version)) goto end;
    } else if(!install_java(s,legacy)) goto end;
    error=NULL;
end:
    cJSON_Delete(index);
    cJSON_Delete(version);
    return error;
}

// Legacy --server bypasses the multiplayer menu's SRV lookup. Keep the
// saved address intact and resolve only the worker's launch copy.
static bool prepare_server(Installation *g) {
    if(!*g->server) return true;
    bool legacy=*g->instance_id?g->java_major==8:!strcmp(g->version,"1.8");
    if(!legacy || strchr(g->server,':')) return true;
    char target[sizeof g->server];
    SDL_strlcpy(target,g->server,sizeof target);
    int port=server_target(target);
    size_t len=strlen(target);
    if(len && target[len-1]=='.') target[len-1]=0;
    if(port<=0 || port>65535 || !valid_server_address(target) || strchr(target,':')) return false;
    return fmt(g->server,"%s:%d",target,port);
}

int SDLCALL prepare_game(void *data) {
    Installation *g=data;
    Setup setup={.game=g,.curl=SDL_GetAtomicInt(&g->cancel)?NULL:connection(g)};
    g->error=install(&setup);
    if(!g->error && !SDL_GetAtomicInt(&g->cancel) && !prepare_server(g))
        g->error="Invalid server address in the Minecraft DNS record.";
    if(setup.curl) curl_easy_cleanup(setup.curl);
    SDL_SetAtomicInt(&g->done,1);
    return g->error?1:0;
}
