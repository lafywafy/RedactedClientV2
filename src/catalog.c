#include "catalog.h"
#include "settings.h"
#include <SDL3_image/SDL_image.h>
#include "../vendor/cJSON.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <curl/curl.h>
#include <zlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#define MR "https://api.modrinth.com/v2"
#define CF "https://api.curseforge.com/v1"
#define META_ROOT "https://meta.prismlauncher.org/v1"
#define copy_to(dst,src) SDL_strlcpy(dst,src,sizeof(dst))
#define item cJSON_GetObjectItemCaseSensitive
#define each(element,array) cJSON_ArrayForEach(element,(array))
#define MB (1024u*1024u)
const char *const loader_names[]={"Fabric","Forge","NeoForge","Quilt"};
static const char *const loader_id[]={"fabric","forge","neoforge","quilt"};
static const char *const component[]={"net.fabricmc.fabric-loader","net.minecraftforge","net.neoforged","org.quiltmc.quilt-loader"};
static const int cf_loader[]={4,1,6,5};
static bool starts_with(const char *s,const char *prefix) {
    return !strncmp(s,prefix,strlen(prefix));
}
static bool ends_with(const char *s,const char *suffix) {
    size_t n=strlen(s),len=strlen(suffix);
    return n>=len && !strcmp(s+n-len,suffix);
}

typedef struct {
    CatalogJob *job;
    CURL *curl;
    char stage[1200],game[1250];
    Uint64 bytes;
} Context;

static const char *value(cJSON *v) {
    return cJSON_IsString(v)?v->valuestring:"";
}
static const char *field(cJSON *v,const char *key) { return value(item(v,key)); }
static int number(cJSON *v,const char *key) {
    cJSON *n=item(v,key);
    return cJSON_IsNumber(n)?n->valueint:0;
}
static bool contains(cJSON *list,const char *s) {
    cJSON *v;
    each(v,list) if(!SDL_strcasecmp(value(v),s)) return true;
    return false;
}
static bool token(const char *s) {
    return *s && strlen(s)<64 && strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-+")==strlen(s)
        && !strstr(s,"..") && *s!='.';
}
static bool fail(Context *c,const char *fmt,...) {
    char *message=c->job->error;
    if(!*message) {
        va_list args;
        va_start(args,fmt);
        SDL_vsnprintf(message,sizeof c->job->error,fmt,args);
        va_end(args);
    }
    return false;
}
static char api_key[240];
void init_catalog_key(void) {
    const char *key=SDL_getenv("CURSEFORGE_API_KEY");
    char *local=NULL;
#ifdef LOCAL_CF_FILE
    if(!key || !*key) {
        local=SDL_LoadFile(LOCAL_CF_FILE,NULL);
        if(local) {
            local[strcspn(local,"\r\n")]=0;
            key=local;
        }
    }
#endif
    if(key && strlen(key)<sizeof api_key && !strpbrk(key," \t\r\n")) copy_to(api_key,key);
    SDL_free(local);
    SDL_unsetenv_unsafe("CURSEFORGE_API_KEY");
}
bool curse_available(void) { return *api_key!=0; }
typedef struct {
    Context *ctx;
    SDL_IOStream *file;
    EVP_MD_CTX *digest;
    char *data;
    size_t size,capacity,limit;
} Transfer;

static size_t receive(char *src,size_t size,size_t count,void *opaque) {
    Transfer *t=opaque;
    size_t n=size*count;
    if(t->file) {
        long status=0;
        curl_easy_getinfo(t->ctx->curl,CURLINFO_RESPONSE_CODE,&status);
        if(status!=200) return n;
        if(t->size+n>512*MB || t->ctx->bytes+n>8ULL*1024*MB ||
           !EVP_DigestUpdate(t->digest,src,n) || SDL_WriteIO(t->file,src,n)!=n) return 0;
        t->ctx->bytes+=n;
    } else {
        if(t->size+n>(t->limit?t->limit:32*MB)) return 0;
        if(t->size+n+1>t->capacity) {
            t->capacity=SDL_max(t->size+n+1,t->capacity*2);
            char *data=SDL_realloc(t->data,t->capacity);
            if(!data) return 0;
            t->data=data;
        }
        memcpy(t->data+t->size,src,n);
        t->data[t->size+n]=0;
    }
    t->size+=n;
    return n;
}
static int progress(void *opaque,curl_off_t total,curl_off_t now,curl_off_t up,curl_off_t sent) {
    CatalogJob *j=opaque;
    SDL_SetAtomicInt(&j->percent,total>0?(int)(100.0*now/total):0);
    return SDL_GetAtomicInt(&j->cancel);
}
static bool trusted_download(const char *url) {
    static const char *hosts[]={"https://cdn.modrinth.com/","https://cdn-raw.modrinth.com/",
        "https://edge.forgecdn.net/","https://mediafilez.forgecdn.net/","https://media.forgecdn.net/",
        "https://raw.githubusercontent.com/","https://github.com/","https://gitlab.com/",
        "https://release-assets.githubusercontent.com/","https://objects.githubusercontent.com/",META_ROOT "/"};
    if(!url || strpbrk(url,"\\\r\n")) return false;
    for(size_t i=0;i<SDL_arraysize(hosts);i++) if(starts_with(url,hosts[i])) return true;
    return false;
}
static bool request(Context *c,const char *url,Transfer *t) {
    if(SDL_GetAtomicInt(&c->job->cancel)) return false;
    bool cf=starts_with(url,CF "/");
    struct curl_slist *headers=NULL;
    if(cf) {
        if(!curse_available()) return fail(c,"Set CURSEFORGE_API_KEY and restart to browse CurseForge.");
        char header[256];
        SDL_snprintf(header,sizeof header,"x-api-key: %s",api_key);
        headers=curl_slist_append(NULL,header);
        if(!headers) return false;
    }
    CURL *h=c->curl;
    curl_easy_reset(h);
    curl_easy_setopt(h,CURLOPT_URL,url);
    curl_easy_setopt(h,CURLOPT_USERAGENT,"lafywafy/RedactedClientV2/2.0 (https://github.com/lafywafy/RedactedClientV2)");
    curl_easy_setopt(h,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(h,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(h,CURLOPT_CONNECTTIMEOUT,12L);
    curl_easy_setopt(h,CURLOPT_TIMEOUT,t->file?600L:t->limit?6L:35L);
    curl_easy_setopt(h,CURLOPT_LOW_SPEED_LIMIT,128L);
    curl_easy_setopt(h,CURLOPT_LOW_SPEED_TIME,25L);
    curl_easy_setopt(h,CURLOPT_FAILONERROR,1L);
    curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(h,CURLOPT_WRITEDATA,t);
    curl_easy_setopt(h,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(h,CURLOPT_XFERINFOFUNCTION,progress);
    curl_easy_setopt(h,CURLOPT_XFERINFODATA,c->job);
    curl_easy_setopt(h,CURLOPT_ACCEPT_ENCODING,"");
#ifdef _WIN32
    curl_easy_setopt(h,CURLOPT_SSL_OPTIONS,(long)CURLSSLOPT_NATIVE_CA);
#endif
    CURLcode code;
    long status=0;
    // Validate each CDN redirect. Authenticated API requests never follow one.
    for(int hop=0;hop<=4;hop++) {
        code=curl_easy_perform(h);
        curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&status);
        if(!t->file || cf || code!=CURLE_OK || status<300 || status>=400) break;
        char *next=NULL;
        curl_easy_getinfo(h,CURLINFO_REDIRECT_URL,&next);
        if(!trusted_download(next) || curl_easy_setopt(h,CURLOPT_URL,next)!=CURLE_OK) break;
    }
    curl_slist_free_all(headers);
    if(status==429) return fail(c,"Request limit reached. Wait a minute and retry.");
    if(cf && (status==401 || status==403)) return fail(c,"CurseForge denied access. Check CURSEFORGE_API_KEY.");
    if(status && status!=200) return fail(c,"Download unavailable (HTTP %ld). Try another release.",status);
    if(code!=CURLE_OK) return fail(c,"Download failed. %s",curl_easy_strerror(code));
    return status==200 && t->size;
}
static cJSON *api(Context *c,const char *fmt,...) {
    char url[4096];
    va_list args;
    va_start(args,fmt);
    int len=SDL_vsnprintf(url,sizeof url,fmt,args);
    va_end(args);
    Transfer t={.ctx=c};
    cJSON *response=NULL;
    if(len>0 && (size_t)len<sizeof url && request(c,url,&t)) response=cJSON_Parse(t.data);
    SDL_free(t.data);
    if(!response) fail(c,"Could not read the catalog. Retry in a moment.");
    return response;
}
static bool download(Context *c,const char *url,const char *path,const char *hash) {
    if(!trusted_download(url)) return fail(c,"Blocked an untrusted download source.");
    size_t len=strlen(hash);
    const EVP_MD *md=len==128?EVP_sha512():len==64?EVP_sha256():len==40?EVP_sha1():NULL;
    if(!md || strspn(hash,"0123456789abcdefABCDEF")!=len) return fail(c,"Missing or invalid file hash.");
    SDL_PathInfo info;
    if(SDL_GetPathInfo(path,&info)) return fail(c,"Duplicate file in this instance. Check selected mods.");
    Transfer t={.ctx=c,.digest=EVP_MD_CTX_new(),.file=SDL_IOFromFile(path,"wb")};
    unsigned char bytes[EVP_MAX_MD_SIZE];
    unsigned int n=0;
    bool ok=t.file && t.digest && EVP_DigestInit_ex(t.digest,md,NULL) &&
        request(c,url,&t) && EVP_DigestFinal_ex(t.digest,bytes,&n);
    if(t.file && !SDL_CloseIO(t.file)) ok=false;
    EVP_MD_CTX_free(t.digest);
    if(!ok || n*2!=len) return fail(c,"Cannot write the downloaded file.");
    char actual[EVP_MAX_MD_SIZE*2+1];
    for(unsigned i=0;i<n;i++) SDL_snprintf(actual+i*2,3,"%02x",bytes[i]);
    return !SDL_strcasecmp(hash,actual) || fail(c,"File hash mismatch. Installation stopped.");
}

#include "catalog_loaders.inc"
#include "catalog_icons.inc"
#include "catalog_projects.inc"
#include "catalog_packs.inc"
#include "catalog_install.inc"
