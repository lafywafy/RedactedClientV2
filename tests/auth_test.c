#define AUTH_TEST
#include <SDL3/SDL.h>
static bool test_browser(const char *);
#define SDL_OpenURL test_browser
#include "../src/auth.c"
#define CHECK(expr) do { if(!(expr)) {fprintf(stderr,"failed at line %d: %s\n",__LINE__,#expr);exit(1);} } while(0)

static bool test_browser(const char *url) {
    CHECK(strstr(url,"scope=XboxLive.signin%20offline_access"));
    CHECK(strstr(url,"code_challenge_method=S256"));
    CHECK(strstr(url,default_id));
    const char *port=strstr(url,"localhost%3A");
    const char *state=strstr(url,"&state=");
    CHECK(port && state);
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_port=htons(atoi(port+strlen("localhost%3A")));
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    SOCKET client=socket(AF_INET,SOCK_STREAM,0);
    CHECK(client!=INVALID_SOCKET && !connect(client,(struct sockaddr *)&addr,sizeof addr));
    char msg[512];
    int n=snprintf(msg,sizeof msg,"GET /?code=mock&state=%.43s HTTP/1.1\r\nHost: localhost\r\n\r\n",state+7);
    CHECK(send(client,msg,n,0)==n);
    closesocket(client);
    return true;
}
static int mode;
static cJSON *request(Account *a,const char *url,const char *body,const char *token) {
    (void)a;
    if(!strcmp(url,MS "token")) {
        if(mode==2) {
            CHECK(strstr(body,"refresh_token=one%2Btwo"));
            CHECK(strstr(body,"scope=XboxLive.signin%20offline_access"));
        }
        return cJSON_Parse(mode==2?"{\"access_token\":\"ms\",\"refresh_token\":\"rotated\"}":
                                  "{\"access_token\":\"ms\",\"refresh_token\":\"one+two\"}");
    }
    if(strstr(url,"user.auth.xboxlive.com")) {
        CHECK(strstr(body,"\"RpsTicket\":\"d=ms\""));
        return cJSON_Parse("{\"Token\":\"user\"}");
    }
    if(strstr(url,"xsts.auth.xboxlive.com")) {
        CHECK(strstr(body,"\"UserTokens\":[\"user\"]"));
        if(mode==3) return NULL;
        return cJSON_Parse("{\"Token\":\"xsts\",\"DisplayClaims\":{\"xui\":[{\"uhs\":\"hash\"}]}}");
    }
    if(!strcmp(url,API "authentication/login_with_xbox")) {
        CHECK(strstr(body,"XBL3.0 x=hash;xsts"));
        return cJSON_Parse("{\"access_token\":\"game\",\"expires_in\":3600}");
    }
    CHECK(token && !strcmp(token,"game"));
    if(!strcmp(url,API "entitlements/mcstore"))
        return cJSON_Parse(mode==1?"{\"items\":[]}":"{\"items\":[{\"name\":\"product_minecraft\"}]}");
    CHECK(!strcmp(url,API "minecraft/profile"));
    return cJSON_Parse(mode==4?"{}":"{\"name\":\"Player\",\"id\":\"1234567890abcdef1234567890abcdef\"}");
}

static cJSON *post_skin(Account *a) {
    CHECK(!strcmp(a->token,"test"));
    return cJSON_Parse("{\"id\":\"profile1\",\"skins\":[{\"state\":\"ACTIVE\","
        "\"variant\":\"SLIM\",\"url\":\"https://textures.minecraft.net/texture/123abc\"}]}");
}

int main(void) {
    CHECK(auth_init());
    Account upload={.token="test",.id="profile1",.slim=true,.skin_png="mock",.skin_size=4,.expires=UINT64_MAX};
    CHECK(!upload_skin(&upload) && !upload.error && SDL_GetAtomicInt(&upload.done));
    upload.slim=false;
    CHECK(upload_skin(&upload) && upload.error);
    upload.slim=true;
    upload.id[0]='x';
    CHECK(upload_skin(&upload) && upload.error);
    CHECK(valid_id(default_id) && !valid_id("invalid"));
    char proof[45];
    challenge(proof,"dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk");
    CHECK(!strcmp(proof,"E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
    bool denied=false;
    char bad[]="GET /?code=test&state=wrong HTTP/1.1";
    char dup[]="GET /?code=a&code=b&state=s HTTP/1.1";
    char good[]="GET /?code=a%2Bb&state=s HTTP/1.1";
    char err[]="GET /?error=access_denied&state=s HTTP/1.1";
    CHECK(!callback(bad,"s",&denied));
    CHECK(!callback(dup,"s",&denied));
    CHECK(!strcmp(callback(good,"s",&denied),"a%2Bb"));
    CHECK(!callback(err,"s",&denied) && denied);
    bool slim=false;
    cJSON *profile=cJSON_Parse("{\"skins\":["
        "{\"state\":\"INACTIVE\",\"url\":\"https://textures.minecraft.net/texture/123\"},"
        "{\"state\":\"ACTIVE\",\"url\":\"https://example.com/texture/123\"},"
        "{\"state\":\"ACTIVE\",\"variant\":\"SLIM\",\"url\":\"http://textures.minecraft.net/texture/abc123\"}]}");
    const char *hash=active_skin(profile,&slim);
    CHECK(hash && !strcmp(hash,"abc123") && slim);
    cJSON_Delete(profile);
    profile=cJSON_Parse("{\"skins\":[{\"state\":\"ACTIVE\",\"url\":\"https://textures.minecraft.net/texture/abc?bad\"}]}");
    CHECK(!active_skin(profile,&slim) && !slim);
    cJSON_Delete(profile);
    Account a={0};
    char *form=authorize(&a,default_id);
    CHECK(form && strstr(form,"code=mock") && strstr(form,"code_verifier="));
    discard(form);
    CHECK(exchange(&a,"test") && !strcmp(a.name,"Player") && !strcmp(a.token,"game"));
    mode=2;
    SDL_unsetenv_unsafe("REDACTED_CLIENT_ID");
    authenticate(&a);
    CHECK(!a.error && !strcmp(a.refresh,"rotated") && SDL_GetAtomicInt(&a.done));
    auth_clear(&a);
    CHECK(!a.token && !a.refresh);
    for(mode=1;mode<=4;mode++) {
        if(mode==2) continue;
        CHECK(!exchange(&a,"test") && a.error && !a.token);
    }
    auth_quit();
    puts("Native authentication checks passed");
    return 0;
}


