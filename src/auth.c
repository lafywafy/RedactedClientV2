#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/select.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define closesocket close
#endif
#include <curl/curl.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../vendor/cJSON.h"
#include "auth.h"

#define MS "https://login.microsoftonline.com/consumers/oauth2/v2.0/"
#define API "https://api.minecraftservices.com/"
#define SCOPE "XboxLive.signin%%20offline_access"
static const char default_id[]="1990cb9a-0d6b-4eaa-b60b-e322d10bcf7c";

bool auth_init(void) { return curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK; }
void auth_quit(void) { curl_global_cleanup(); }
static void discard(char *s) {
    if(s) { SDL_memset(s,0,strlen(s)); SDL_free(s); }
}
void auth_clear(Account *a) {
    SDL_free(a->capes);
    SDL_free(a->skin_png);
    discard(a->refresh);
    discard(a->token);
    SDL_zero(*a);
}

static bool valid_id(const char *id) {
    if(strlen(id)!=36) return false;
    bool nonzero=false;
    for(int i=0;i<36;i++) {
        if(i==8 || i==13 || i==18 || i==23) {
            if(id[i]!='-') return false;
        } else {
            if(!SDL_isxdigit(id[i])) return false;
            if(id[i]!='0') nonzero=true;
        }
    }
    return nonzero;
}

static void base64url(char out[45],const unsigned char in[32]) {
    EVP_EncodeBlock((unsigned char *)out,in,32);
    out[43]=0;
    for(int i=0;i<43;i++) {
        if(out[i]=='+') out[i]='-';
        if(out[i]=='/') out[i]='_';
    }
}
static void challenge(char out[45],const char *verifier) {
    unsigned char hash[32];
    SHA256((const unsigned char *)verifier,strlen(verifier),hash);
    base64url(out,hash);
}

static bool readable(SOCKET fd) {
#ifndef _WIN32
    if(fd>=FD_SETSIZE) return false;
#endif
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(fd,&fds);
    struct timeval timeout={0,100000};
    return select((int)fd+1,&fds,NULL,NULL,&timeout)>0;
}

// Return the original form-encoded code, rejecting duplicates and unrelated requests.
static char *callback(char *line,const char *state,bool *denied) {
    if(strncmp(line,"GET /?",6)) return NULL;
    char *end=strstr(line," HTTP/");
    if(!end) return NULL;
    *end=0;
    char *code=NULL,*received=NULL;
    bool error=false;
    for(char *p=line+6;p;) {
        char *next=strchr(p,'&');
        if(next) *next++=0;
        if(!strncmp(p,"state=",6)) {
            if(received) return NULL;
            received=p+6;
        } else if(!strncmp(p,"code=",5)) {
            if(code) return NULL;
            code=p+5;
        } else if(!strncmp(p,"error=",6)) error=true;
        p=next;
    }
    if(!received || strcmp(received,state)) return NULL;
    *denied=error;
    return !error && code && *code ? code : NULL;
}

static char *authorize(Account *a,const char *id) {
    char verifier[45],state[45],proof[45],url[1024],redirect[96];
    unsigned char random[64];
    a->error="Could not start Microsoft browser sign-in.";
    if(RAND_bytes(random,sizeof random)!=1) return NULL;
    base64url(verifier,random);
    base64url(state,random+32);
    challenge(proof,verifier);
    SOCKET listener=socket(AF_INET,SOCK_STREAM,0);
    if(listener==INVALID_SOCKET) return NULL;
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    socklen_t len=sizeof addr;
    char *form=NULL;
    if(bind(listener,(struct sockaddr *)&addr,len) || listen(listener,4) ||
       getsockname(listener,(struct sockaddr *)&addr,&len)) goto finish;
    SDL_snprintf(redirect,sizeof redirect,"http%%3A%%2F%%2Flocalhost%%3A%u%%2F",ntohs(addr.sin_port));
    SDL_snprintf(url,sizeof url,MS "authorize?client_id=%s&response_type=code&redirect_uri=%s"
        "&scope=" SCOPE "&response_mode=query&prompt=select_account&state=%s&code_challenge=%s&code_challenge_method=S256",
        id,redirect,state,proof);
    if(SDL_GetAtomicInt(&a->cancel) || !SDL_OpenURL(url)) goto finish;
    a->error="Microsoft sign-in timed out.";
    Uint64 limit=SDL_GetTicks()+300000;
    while(!SDL_GetAtomicInt(&a->cancel) && SDL_GetTicks()<limit) {
        if(!readable(listener)) continue;
        SOCKET client=accept(listener,NULL,NULL);
        if(client==INVALID_SOCKET) continue;
        char line[16384]={0};
        size_t used=0;
        Uint64 until=SDL_GetTicks()+2000;
        while(used<sizeof line-1 && SDL_GetTicks()<until && !SDL_GetAtomicInt(&a->cancel)) {
            if(!readable(client)) continue;
            int n=recv(client,line+used,(int)(sizeof line-used-1),0);
            if(n<=0) break;
            used+=n;
            if(strstr(line,"\r\n\r\n")) break;
        }
        bool denied=false;
        char *code=strstr(line,"\r\n\r\n")?callback(line,state,&denied):NULL;
        const char *reply=code?"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\nReturn to Redacted Client to finish signing in."
            :"HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\nSign-in was not completed.";
#ifdef MSG_NOSIGNAL
        send(client,reply,(int)strlen(reply),MSG_NOSIGNAL);
#else
#ifdef SO_NOSIGPIPE
        int yes=1;
        setsockopt(client,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof yes);
#endif
        send(client,reply,(int)strlen(reply),0);
#endif
        closesocket(client);
        if(denied) { a->error="Microsoft declined or canceled sign-in."; break; }
        if(code) {
            SDL_SetAtomicInt(&a->sign_in_approved,1);
            SDL_asprintf(&form,"client_id=%s&grant_type=authorization_code&redirect_uri=%s&code_verifier=%s&code=%s",id,redirect,verifier,code);
            break;
        }
    }
finish:
    closesocket(listener);
    SDL_memset(verifier,0,sizeof verifier);
    SDL_memset(random,0,sizeof random);
    return form;
}

typedef struct { char *bytes; size_t length; } Buffer;
static size_t receive(char *data,size_t size,size_t count,void *ctx) {
    Buffer *b=ctx;
    size_t n=size*count;
    if(n>2097152-b->length) return 0;
    char *p=SDL_realloc(b->bytes,b->length+n+1);
    if(!p) return 0;
    b->bytes=p;
    memcpy(p+b->length,data,n);
    b->length+=n;
    p[b->length]=0;
    return n;
}
static int progress(void *ctx,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d) {
    (void)a;(void)b;(void)c;(void)d;
    return SDL_GetAtomicInt(&((Account *)ctx)->cancel);
}
static const char *field(cJSON *json,const char *key) {
    const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json,key));
    return s && *s ? s : NULL;
}
// Only the single login worker accesses this service-wide deadline.
static Sint64 session_after;
#ifndef AUTH_TEST
static void cooldown_file(bool write) {
    char *dir=SDL_GetPrefPath(NULL,"Redacted Client V2");
    if(!dir) return;
    char path[1150],buf[32];
    SDL_snprintf(path,sizeof path,"%sminecraft-session.retry",dir);
    SDL_free(dir);
    if(write) {
        int n=SDL_snprintf(buf,sizeof buf,"%lld",(long long)session_after);
        SDL_SaveFile(path,buf,n);
    } else {
        SDL_IOStream *file=SDL_IOFromFile(path,"rb");
        if(!file) return;
        size_t n=SDL_ReadIO(file,buf,sizeof buf-1);
        SDL_CloseIO(file);
        buf[n]=0;
        Sint64 saved=strtoll(buf,NULL,10);
        if(saved>session_after && saved<=(Sint64)time(NULL)+86400) session_after=saved;
    }
}
enum { NORMAL_REQUEST, SKIN_UPLOAD, CAPE_PUT, CAPE_DELETE };
static cJSON *transfer(Account *a,const char *url,const char *body,const char *token,int method) {
    bool upload=method==SKIN_UPLOAD;
    bool microsoft=!strcmp(url,MS "token") || !strcmp(url,MS "devicecode");
    a->service=microsoft?"Microsoft OAuth":
        strstr(url,"user.auth.xboxlive.com")?"Xbox Live":
        strstr(url,"xsts.auth.xboxlive.com")?"Xbox XSTS":
        strstr(url,"login_with_xbox")?"Minecraft session":
        strstr(url,"entitlements/")?"Minecraft ownership":"Minecraft profile";
    a->http_status=0;
    CURL *curl=curl_easy_init();
    if(!curl) return NULL;
    Buffer b={0};
    struct curl_slist *headers=NULL;
    char *bearer=NULL;
    if(token) {
        if(strpbrk(token,"\r\n") || SDL_asprintf(&bearer,"Authorization: Bearer %s",token)<0) {
            curl_easy_cleanup(curl); return NULL;
        }
        headers=curl_slist_append(NULL,bearer);
        struct curl_slist *uncached=headers?curl_slist_append(headers,"Cache-Control: no-cache, no-store"):NULL;
        if(uncached) headers=uncached;
    } else headers=curl_slist_append(NULL,microsoft?
        "Content-Type: application/x-www-form-urlencoded":"Content-Type: application/json");
    if(method==CAPE_PUT || method==CAPE_DELETE) {
        struct curl_slist *json=headers?curl_slist_append(headers,"Content-Type: application/json"):NULL;
        if(!json) {
            curl_slist_free_all(headers);
            discard(bearer);
            curl_easy_cleanup(curl);
            return NULL;
        }
        headers=json;
        curl_easy_setopt(curl,CURLOPT_CUSTOMREQUEST,method==CAPE_PUT?"PUT":"DELETE");
    }
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,30L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&b);
    curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,progress);
    curl_easy_setopt(curl,CURLOPT_XFERINFODATA,a);
    curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
#ifdef _WIN32
    curl_easy_setopt(curl,CURLOPT_SSL_OPTIONS,(long)CURLSSLOPT_NATIVE_CA);
#endif
    curl_mime *form=NULL;
    bool ready=headers!=NULL;
    if(upload) {
        form=curl_mime_init(curl);
        curl_mimepart *variant=form?curl_mime_addpart(form):NULL;
        curl_mimepart *file=form?curl_mime_addpart(form):NULL;
        ready=ready && variant && file && !curl_mime_name(variant,"variant") &&
            !curl_mime_data(variant,a->slim?"slim":"classic",CURL_ZERO_TERMINATED) &&
            !curl_mime_name(file,"file") && !curl_mime_filename(file,"skin.png") &&
            !curl_mime_type(file,"image/png") && !curl_mime_data(file,a->skin_png,a->skin_size) &&
            !curl_easy_setopt(curl,CURLOPT_MIMEPOST,form);
    } else if(body) curl_easy_setopt(curl,CURLOPT_POSTFIELDS,body);
    CURLcode result=ready ? curl_easy_perform(curl) : CURLE_OUT_OF_MEMORY;
    long http=0;
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http);
    a->http_status=http;
    if(http==429 && !strcmp(url,API "authentication/login_with_xbox")) {
        curl_off_t delay=0;
        curl_easy_getinfo(curl,CURLINFO_RETRY_AFTER,&delay);
        session_after=(Sint64)time(NULL)+(delay>0?delay:60)+1;
        cooldown_file(true);
    }
    curl_mime_free(form);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);
    discard(bearer);
    cJSON *json=b.bytes ? cJSON_Parse(b.bytes) : NULL;
    discard(b.bytes);
    if(result==CURLE_OK && http>=200 && http<300) return json;
    if(result!=CURLE_OK && http>=200 && http<300) a->http_status=0;
    if(result==CURLE_OK && http==400 && !a->refresh && !a->browser_login && !strcmp(url,MS "token")) return json;
    if(result!=CURLE_OK) a->error=curl_easy_strerror(result);
    else if(http==429) a->error="Too many requests. Wait before trying again.";
    else if(http>=500) a->error="The service is temporarily unavailable. Try again later.";
    else if(!strcmp(url,MS "token") && field(json,"error") && !strcmp(field(json,"error"),"invalid_grant"))
        a->error="Microsoft rejected this authorization. Sign in again using Add Microsoft account.";
    else if(upload && http==401) a->error="Session expired. Sign in again.";
    else if(http==404 && !strcmp(url,API "minecraft/profile")) a->error="Set up your Java Edition profile in the official launcher.";
    else if(http==403 && !strncmp(url,API,strlen(API))) a->error="Minecraft denied access. Check app approval and account permissions.";
    else if(http==401 && strstr(url,"xsts.")) {
        double x=cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(json,"XErr"));
        if(x==2148916233.) a->error="Create an Xbox profile first.";
        if(x==2148916235.) a->error="Xbox services are unavailable in this region.";
        if(x==2148916238.) a->error="Check Microsoft family Xbox permissions.";
    }
    cJSON_Delete(json);
    return NULL;
}
static cJSON *request(Account *a,const char *url,const char *body,const char *token) {
    return transfer(a,url,body,token,NORMAL_REQUEST);
}
static cJSON *post_skin(Account *a) {
    return transfer(a,API "minecraft/profile/skins",NULL,a->token,SKIN_UPLOAD);
}
#else
static cJSON *request(Account *,const char *,const char *,const char *);
static cJSON *post_skin(Account *);
#endif

#define TEXTURE_PATH "textures.minecraft.net/texture/"
static const char *texture_hash(const char *url) {
    if(!url) return NULL;
    if(!strncmp(url,"https://" TEXTURE_PATH,8+strlen(TEXTURE_PATH))) url+=8;
    else if(!strncmp(url,"http://" TEXTURE_PATH,7+strlen(TEXTURE_PATH))) url+=7;
    else return NULL;
    const char *hash=url+strlen(TEXTURE_PATH);
    size_t n=strlen(hash);
    if(!n || n>64 || strspn(hash,"0123456789abcdefABCDEF")!=n) return NULL;
    return hash;
}

static const char *active_skin(cJSON *profile,bool *slim) {
    cJSON *skins=cJSON_GetObjectItemCaseSensitive(profile,"skins"),*entry;
    *slim=false;
    if(!cJSON_IsArray(skins)) return NULL;
    cJSON_ArrayForEach(entry,skins) {
        const char *state=field(entry,"state"),*url=field(entry,"url");
        if(!state || strcmp(state,"ACTIVE") || !url) continue;
        const char *hash=texture_hash(url);
        if(!hash) continue;
        const char *variant=field(entry,"variant");
        *slim=variant && !strcmp(variant,"SLIM");
        return hash;
    }
    return NULL;
}

int SDLCALL upload_skin(void *data) {
    Account *a=data;
    a->error="Minecraft could not confirm the skin change.";
    if(a->token && a->skin_png && a->skin_size && SDL_GetTicks()<a->expires) {
        cJSON *profile=post_skin(a);
        const char *id=field(profile,"id");
        bool slim=false;
        if(id && !strcmp(id,a->id) && active_skin(profile,&slim) && slim==a->slim) a->error=NULL;
        cJSON_Delete(profile);
    }
    SDL_SetAtomicInt(&a->done,1);
    return a->error?1:0;
}

// Public profile and texture requests never carry a bearer token.
static char *public_get(Account *a,const char *url,size_t *size) {
#ifndef AUTH_TEST
    CURL *curl=curl_easy_init();
    if(!curl) return NULL;
    Buffer b={0};
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,10L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_MAXFILESIZE_LARGE,(curl_off_t)1048576);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&b);
    curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,progress);
    curl_easy_setopt(curl,CURLOPT_XFERINFODATA,a);
    curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
#ifdef _WIN32
    curl_easy_setopt(curl,CURLOPT_SSL_OPTIONS,(long)CURLSSLOPT_NATIVE_CA);
#endif
    CURLcode result=curl_easy_perform(curl);
    long http=0;
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http);
    curl_easy_cleanup(curl);
    if(result==CURLE_OK && http==200 && b.length<=1048576) {
        *size=b.length;
        return b.bytes;
    } else SDL_free(b.bytes);
#endif
    return NULL;
}
char *cape_texture_data(Account *job,const char *hash,size_t *size) {
    if(!*hash || SDL_GetAtomicInt(&job->cancel)) return NULL;
    char url[128];
    SDL_snprintf(url,sizeof url,"https://" TEXTURE_PATH "%s",hash);
    return public_get(job,url,size);
}

static void download_skin(Account *a,const char *hash) {
    if(!hash || SDL_GetAtomicInt(&a->cancel)) return;
    a->skin_png=cape_texture_data(a,hash,&a->skin_size);
}
#include "capes.inc"

static void load_skin(Account *a,cJSON *profile) {
    SDL_free(a->skin_png);
    a->skin_png=NULL;
    a->skin_size=0;
    download_skin(a,active_skin(profile,&a->slim));
}

static bool public_texture(cJSON *profile,const char *id,char hash[65]) {
    const char *uuid=field(profile,"id");
    if(!uuid || SDL_strcasecmp(uuid,id)) return false;
    cJSON *entry;
    cJSON_ArrayForEach(entry,cJSON_GetObjectItem(profile,"properties")) {
        const char *name=field(entry,"name"),*value=field(entry,"value");
        if(!name || strcmp(name,"textures") || !value || strlen(value)>8192) continue;
        unsigned char decoded[8193];
        int n=EVP_DecodeBlock(decoded,(const unsigned char *)value,(int)strlen(value));
        if(n<=0) return false;
        decoded[n]=0;
        cJSON *payload=cJSON_Parse((char *)decoded);
        const char *url=field(cJSON_GetObjectItem(cJSON_GetObjectItem(payload,"textures"),"SKIN"),"url");
        const char *key=NULL;
        if(url && SDL_strncmp(url,"http://" TEXTURE_PATH,7+strlen(TEXTURE_PATH))==0) key=url+7+strlen(TEXTURE_PATH);
        else if(url && SDL_strncmp(url,"https://" TEXTURE_PATH,8+strlen(TEXTURE_PATH))==0) key=url+8+strlen(TEXTURE_PATH);
        bool ok=key && *key && strlen(key)<=64 && strspn(key,"0123456789abcdefABCDEF")==strlen(key);
        if(ok) SDL_strlcpy(hash,key,65);
        cJSON_Delete(payload);
        return ok;
    }
    return false;
}

int SDLCALL fetch_public_skin(void *data) {
    Account *a=data;
    char url[160],hash[65];
    SDL_snprintf(url,sizeof url,"https://sessionserver.mojang.com/session/minecraft/profile/%s",a->id);
    size_t size=0;
    char *raw=public_get(a,url,&size);
    cJSON *profile=raw?cJSON_Parse(raw):NULL;
    if(public_texture(profile,a->id,hash)) download_skin(a,hash);
    cJSON_Delete(profile);
    SDL_free(raw);
    SDL_SetAtomicInt(&a->done,1);
    return 0;
}
// Insert a JSON-escaped ticket into a fixed Xbox or Minecraft request.
static cJSON *ticket(Account *a,const char *url,const char *format,const char *value) {
    cJSON *item=cJSON_CreateString(value);
    char *quoted=item?cJSON_PrintUnformatted(item):NULL,*body=NULL;
    cJSON_Delete(item);
    if(!quoted) return NULL;
    SDL_asprintf(&body,format,quoted);
    cJSON_free(quoted);
    cJSON *result=body?request(a,url,body,NULL):NULL;
    discard(body);
    return result;
}

static cJSON *minecraft_session(Account *a,const char *identity) {
#ifndef AUTH_TEST
    cooldown_file(false);
#endif
    for(int attempt=0;attempt<2;attempt++) {
        Sint64 left;
        while((left=session_after-(Sint64)time(NULL))>0 && !SDL_GetAtomicInt(&a->cancel)) {
            SDL_SetAtomicInt(&a->wait_seconds,(int)SDL_min(left,SDL_MAX_SINT32));
            SDL_Delay(100);
        }
        SDL_SetAtomicInt(&a->wait_seconds,0);
        if(SDL_GetAtomicInt(&a->cancel)) return NULL;
        a->http_status=0;
        cJSON *result=ticket(a,API "authentication/login_with_xbox","{\"identityToken\":%s}",identity);
        if(result || a->http_status!=429) return result;
    }
    a->error="Minecraft is still rate-limiting sign-in. Your saved login has been kept.";
    return NULL;
}

// The long device grant stays on the worker. Only the short user code is
// published to the local UI, and only while Microsoft is waiting for approval.
static cJSON *device_grant(Account *a) {
    char body[256];
    SDL_snprintf(body,sizeof body,"client_id=%s&scope=" SCOPE,a->client_id);
    a->error="Could not start device sign-in. Please try again.";
    cJSON *challenge=request(a,MS "devicecode",body,NULL);
    const char *code=field(challenge,"user_code"),*grant=field(challenge,"device_code");
    const char *uri=field(challenge,"verification_uri");
    double seconds=cJSON_GetNumberValue(cJSON_GetObjectItem(challenge,"expires_in"));
    double interval=cJSON_GetNumberValue(cJSON_GetObjectItem(challenge,"interval"));
    char *form=NULL;
    if(code && strlen(code)<sizeof a->user_code && strspn(code,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-")==strlen(code) &&
       grant && uri && seconds>=1 && seconds<=86400) {
        char *escaped=curl_easy_escape(NULL,grant,0);
        if(escaped) SDL_asprintf(&form,"grant_type=urn:ietf:params:oauth:grant-type:device_code&client_id=%s&device_code=%s",a->client_id,escaped);
        curl_free(escaped);
        SDL_strlcpy(a->user_code,code,sizeof a->user_code);
        a->verification_uri=!SDL_strcasecmp(uri,"https://www.microsoft.com/link")?
            "https://www.microsoft.com/link":"https://microsoft.com/devicelogin";
    }
    cJSON_Delete(challenge);
    if(!form) return NULL;
    Uint64 deadline=SDL_GetTicks()+(Uint64)(seconds*1000);
    Uint64 delay=interval>=1 && interval<=seconds?(Uint64)(interval*1000):5000;
    SDL_SetAtomicInt(&a->device_ready,1);
    cJSON *result=NULL;
    while(!SDL_GetAtomicInt(&a->cancel)) {
        Uint64 next=SDL_min(deadline,SDL_GetTicks()+delay);
        while(SDL_GetTicks()<next && !SDL_GetAtomicInt(&a->cancel)) SDL_Delay(100);
        if(SDL_GetAtomicInt(&a->cancel)) break;
        if(SDL_GetTicks()>=deadline) { a->error="The code expired. Start device sign-in again."; break; }
        a->error="Microsoft could not complete device sign-in.";
        result=request(a,MS "token",form,NULL);
        const char *error=field(result,"error");
        if(!error) break;
        bool pending=!strcmp(error,"authorization_pending") || !strcmp(error,"slow_down");
        if(!strcmp(error,"slow_down")) delay+=5000;
        if(!strcmp(error,"authorization_declined") || !strcmp(error,"access_denied"))
            a->error="Microsoft sign-in was declined.";
        else if(!strcmp(error,"expired_token")) a->error="The code expired. Start device sign-in again.";
        else if(!strcmp(error,"invalid_client") || !strcmp(error,"unauthorized_client"))
            a->error="Device sign-in is unavailable for this app.";
        cJSON_Delete(result);
        result=NULL;
        if(!pending) break;
    }
    SDL_SetAtomicInt(&a->device_ready,0);
    discard(form);
    if(field(result,"access_token")) SDL_SetAtomicInt(&a->sign_in_approved,1);
    return result;
}

static bool exchange(Account *a,const char *form) {
    cJSON *ms=NULL,*user=NULL,*xsts=NULL,*login=NULL,*store=NULL,*profile=NULL;
    char *rps=NULL,*identity=NULL;
    bool ok=false,owned=false;
    a->error="Microsoft rejected the session. Sign in again.";
    ms=form?request(a,MS "token",form,NULL):device_grant(a);
    const char *access=field(ms,"access_token"),*refresh=field(ms,"refresh_token");
    if(!access || (!refresh && !a->refresh)) goto done;
    a->error="Xbox authentication failed.";
    if(SDL_asprintf(&rps,"d=%s",access)<0) goto done;
    user=ticket(a,"https://user.auth.xboxlive.com/user/authenticate",
        "{\"Properties\":{\"AuthMethod\":\"RPS\",\"SiteName\":\"user.auth.xboxlive.com\",\"RpsTicket\":%s},"
        "\"RelyingParty\":\"http://auth.xboxlive.com\",\"TokenType\":\"JWT\"}",rps);
    const char *user_token=field(user,"Token");
    if(!user_token) goto done;
    a->error="Xbox denied access. Check Xbox profile and permissions.";
    xsts=ticket(a,"https://xsts.auth.xboxlive.com/xsts/authorize",
        "{\"Properties\":{\"SandboxId\":\"RETAIL\",\"UserTokens\":[%s]},"
        "\"RelyingParty\":\"rp://api.minecraftservices.com/\",\"TokenType\":\"JWT\"}",user_token);
    cJSON *claims=cJSON_GetObjectItemCaseSensitive(xsts,"DisplayClaims");
    const char *hash=field(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(claims,"xui"),0),"uhs");
    const char *xsts_token=field(xsts,"Token");
    if(!hash || !xsts_token || SDL_asprintf(&identity,"XBL3.0 x=%s;%s",hash,xsts_token)<0) goto done;
    a->error="Minecraft authentication failed.";
    login=minecraft_session(a,identity);
    const char *token=field(login,"access_token");
    double seconds=cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(login,"expires_in"));
    if(!token || !(seconds>0 && seconds<31536000)) goto done;
    a->error="Could not verify Minecraft ownership.";
    store=request(a,API "entitlements/mcstore",NULL,token);
    cJSON *items=cJSON_GetObjectItemCaseSensitive(store,"items"),*item;
    if(!cJSON_IsArray(items)) goto done;
    cJSON_ArrayForEach(item,items) {
        const char *name=field(item,"name");
        if(name && (!strcmp(name,"game_minecraft") || !strcmp(name,"product_minecraft"))) owned=true;
    }
    if(!owned) { a->error="No Minecraft Java Edition license found."; goto done; }
    a->error="Could not load the Minecraft profile.";
    profile=request(a,API "minecraft/profile",NULL,token);
    const char *name=field(profile,"name"),*id=field(profile,"id");
    if(!name || strlen(name)>32 || !id || strlen(id)!=32 || strspn(id,"0123456789abcdefABCDEF")!=32) goto done;
    const char *xid=field(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(claims,"xui"),0),"xid");
    SDL_strlcpy(a->xuid,xid?xid:"",sizeof a->xuid);
    a->expires=SDL_GetTicks()+(Uint64)(seconds*1000);
    SDL_strlcpy(a->name,name,sizeof a->name);
    SDL_strlcpy(a->id,id,sizeof a->id);
    discard(a->token);
    a->token=SDL_strdup(token);
    if(refresh) { discard(a->refresh); a->refresh=SDL_strdup(refresh); }
    if(!a->token || !a->refresh) goto done;
    a->renew=SDL_GetTicks()+(Uint64)(1000*(seconds>150?seconds-120:seconds*.5));
    load_capes(a,profile);
    load_skin(a,profile);
    a->error=NULL;
    ok=true;
done:
    discard(rps); discard(identity);
    cJSON_Delete(ms); cJSON_Delete(user); cJSON_Delete(xsts);
    cJSON_Delete(login); cJSON_Delete(store); cJSON_Delete(profile);
    return ok;
}

int SDLCALL authenticate(void *data) {
    Account *a=data;
    const char *id=SDL_getenv("REDACTED_CLIENT_ID");
    if(!id || !*id) id=default_id;
    char *form=NULL;
    if(!valid_id(id)) a->error="Invalid REDACTED_CLIENT_ID.";
    else if(a->refresh) {
        a->error="Could not refresh the Microsoft session.";
        char *escaped=curl_easy_escape(NULL,a->refresh,0);
        if(escaped) SDL_asprintf(&form,"client_id=%s&grant_type=refresh_token&refresh_token=%s&scope=" SCOPE,id,escaped);
        curl_free(escaped);
    } else if(a->browser_login) {
        form=authorize(a,id);
    } else if(!SDL_GetAtomicInt(&a->cancel)) {
        SDL_strlcpy(a->client_id,id,sizeof a->client_id);
        exchange(a,NULL);
    }
    if(form && !SDL_GetAtomicInt(&a->cancel)) {
        SDL_strlcpy(a->client_id,id,sizeof a->client_id);
        exchange(a,form);
    }
    discard(form);
    SDL_SetAtomicInt(&a->done,1);
    return 0;
}



