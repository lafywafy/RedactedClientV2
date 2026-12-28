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
    if(!SDL_OpenURL(url)) goto finish;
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
        char *code=callback(line,state,&denied);
        const char *reply=code?"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nConnection: close\r\n\r\nReturn to Redacted Client to finish signing in."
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
        if(denied) { a->error="Microsoft declined or canceled sign-in. Check the app registration."; break; }
        if(code) {
            SDL_asprintf(&form,"client_id=%s&grant_type=authorization_code&redirect_uri=%s&code_verifier=%s&code=%s",id,redirect,verifier,code);
            break;
        }
    }
finish:
    closesocket(listener);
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
#ifndef AUTH_TEST
static cJSON *transfer(Account *a,const char *url,const char *body,const char *token,bool upload) {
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
    } else headers=curl_slist_append(NULL,!strcmp(url,MS "token")?
        "Content-Type: application/x-www-form-urlencoded":"Content-Type: application/json");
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
    curl_mime_free(form);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);
    discard(bearer);
    cJSON *json=b.bytes ? cJSON_Parse(b.bytes) : NULL;
    discard(b.bytes);
    if(result==CURLE_OK && http>=200 && http<300) return json;
    if(result!=CURLE_OK) a->error=curl_easy_strerror(result);
    else if(upload && http==429) a->error="Too many changes. Wait a minute and try again.";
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
    return transfer(a,url,body,token,false);
}
static cJSON *post_skin(Account *a) {
    return transfer(a,API "minecraft/profile/skins",NULL,a->token,true);
}
#else
static cJSON *request(Account *,const char *,const char *,const char *);
static cJSON *post_skin(Account *);
#endif

#define TEXTURE_PATH "textures.minecraft.net/texture/"
static const char *active_skin(cJSON *profile,bool *slim) {
    cJSON *skins=cJSON_GetObjectItemCaseSensitive(profile,"skins"),*entry;
    *slim=false;
    if(!cJSON_IsArray(skins)) return NULL;
    cJSON_ArrayForEach(entry,skins) {
        const char *state=field(entry,"state"),*url=field(entry,"url");
        if(!state || strcmp(state,"ACTIVE") || !url) continue;
        if(!strncmp(url,"https://" TEXTURE_PATH,8+strlen(TEXTURE_PATH))) url+=8;
        else if(!strncmp(url,"http://" TEXTURE_PATH,7+strlen(TEXTURE_PATH))) url+=7;
        else continue;
        const char *hash=url+strlen(TEXTURE_PATH);
        size_t n=strlen(hash);
        if(!n || n>64 || strspn(hash,"0123456789abcdefABCDEF")!=n) continue;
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

// A fresh handle keeps the Minecraft bearer token off the texture request.
static void load_skin(Account *a,cJSON *profile) {
    SDL_free(a->skin_png);
    a->skin_png=NULL;
    a->skin_size=0;
    const char *hash=active_skin(profile,&a->slim);
    if(!hash || SDL_GetAtomicInt(&a->cancel)) return;
#ifndef AUTH_TEST
    char url[128];
    SDL_snprintf(url,sizeof url,"https://" TEXTURE_PATH "%s",hash);
    CURL *curl=curl_easy_init();
    if(!curl) return;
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
        a->skin_png=b.bytes;
        a->skin_size=b.length;
    } else SDL_free(b.bytes);
#endif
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

static bool exchange(Account *a,const char *form) {
    cJSON *ms=NULL,*user=NULL,*xsts=NULL,*login=NULL,*store=NULL,*profile=NULL;
    char *rps=NULL,*identity=NULL;
    bool ok=false,owned=false;
    a->error="Microsoft rejected the session. Sign in again.";
    ms=request(a,MS "token",form,NULL);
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
    login=ticket(a,API "authentication/login_with_xbox","{\"identityToken\":%s}",identity);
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
    } else form=authorize(a,id);
    if(form && !SDL_GetAtomicInt(&a->cancel)) {
        SDL_strlcpy(a->client_id,id,sizeof a->client_id);
        exchange(a,form);
    }
    discard(form);
    SDL_SetAtomicInt(&a->done,1);
    return 0;
}



