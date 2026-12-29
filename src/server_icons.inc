#ifdef _WIN32
#include <winsock2.h>
#include <windns.h>
#else
#include <arpa/nameser.h>
#include <resolv.h>
#endif
#include <curl/curl.h>
#include <openssl/sha.h>
#include "../vendor/cJSON.h"

enum { ICON_LIMIT=65536 };
static SDL_Thread *icon_thread;
static SDL_AtomicInt icon_stop,icon_done,icon_revision;
static bool icons_enabled;
static int displayed_revision;
static char (*icon_hosts)[260];
static int icon_count;

void enable_server_icons(void) { icons_enabled=true; }

static void icon_path(char *path,const char *host)
{
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256((const unsigned char *)host,SDL_strlen(host),hash);
    int n=SDL_snprintf(path,1200,"%sserver-icons/",data_root);
    for(int i=0;i<SHA256_DIGEST_LENGTH;i++)
        SDL_snprintf(path+n+2*i,3,"%02x",hash[i]);
    SDL_strlcat(path,".png",1200);
}

// Java uses a Minecraft SRV record for addresses without an explicit port.
static int server_target(char target[260])
{
    char *colon=SDL_strchr(target,':');
    if(colon) {
        *colon=0;
        return SDL_atoi(colon+1);
    }
    if(strspn(target,"0123456789.")!=SDL_strlen(target)) {
        char query[280];
        SDL_snprintf(query,sizeof query,"_minecraft._tcp.%s",target);
#ifdef _WIN32
        DNS_RECORDA *records=NULL;
        if(!DnsQuery_A(query,DNS_TYPE_SRV,DNS_QUERY_STANDARD,NULL,&records,NULL)) {
            int port=25565;
            for(DNS_RECORDA *rec=records;rec;rec=rec->pNext) {
                if(rec->wType!=DNS_TYPE_SRV) continue;
                SDL_strlcpy(target,rec->Data.SRV.pNameTarget,260);
                port=rec->Data.SRV.wPort;
                break;
            }
            DnsRecordListFree((DNS_RECORD *)records,DnsFreeRecordList);
            return port;
        }
#else
        unsigned char answer[4096];
        int size=res_query(query,ns_c_in,ns_t_srv,answer,sizeof answer);
        ns_msg message;
        if(size>0 && size<=sizeof answer && ns_initparse(answer,size,&message)==0) {
            for(int i=0;i<ns_msg_count(message,ns_s_an);i++) {
                ns_rr record;
                if(ns_parserr(&message,ns_s_an,i,&record)<0 ||
                   ns_rr_type(record)!=ns_t_srv || ns_rr_rdlen(record)<7) continue;
                const unsigned char *data=ns_rr_rdata(record);
                char name[260];
                if(dn_expand(answer,answer+size,data+6,name,sizeof name)>0) {
                    SDL_strlcpy(target,name,260);
                    return ns_get16(data+4);
                }
            }
        }
#endif
    }
    return 25565;
}

static int varint(Uint8 *out,unsigned value)
{
    int n=0;
    do {
        out[n++]=(value&127)|(value>127?128:0);
        value>>=7;
    } while(value);
    return n;
}

static bool transfer_bytes(CURL *curl,Uint8 *data,size_t len,bool send,Uint64 deadline)
{
    while(len && SDL_GetTicks()<deadline && !SDL_GetAtomicInt(&icon_stop)) {
        size_t used=0;
        CURLcode result=send?curl_easy_send(curl,data,len,&used):curl_easy_recv(curl,data,len,&used);
        if(result==CURLE_AGAIN) {
            SDL_Delay(10);
            continue;
        }
        if(result!=CURLE_OK || !used) return false;
        data+=used;
        len-=used;
    }
    return !len;
}

static unsigned read_varint(CURL *curl,Uint64 deadline)
{
    unsigned value=0;
    for(int shift=0;shift<=28;shift+=7) {
        Uint8 byte;
        if(!transfer_bytes(curl,&byte,1,false,deadline)) break;
        value|=(unsigned)(byte&127)<<shift;
        if(!(byte&128)) return value;
    }
    return SDL_MAX_UINT32;
}

static char *server_status(const char *host)
{
    char target[260],url[300];
    SDL_strlcpy(target,host,sizeof target);
    int port=server_target(target);
    if(!port || SDL_GetAtomicInt(&icon_stop)) return NULL;
    SDL_snprintf(url,sizeof url,"http://%s:%d/",target,port);
    CURL *curl=curl_easy_init();
    if(!curl) return NULL;
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_PROXY,"");
    curl_easy_setopt(curl,CURLOPT_CONNECT_ONLY,1L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,2500L);
    char *json=NULL;
    if(curl_easy_perform(curl)!=CURLE_OK) goto done;
    // Handshake in status mode, followed by the empty status request.
    Uint8 packet[280];
    int n=3;
    packet[n++]=0;
    n+=varint(packet+n,47);
    int length=(int)SDL_strlen(host);
    const char *colon=SDL_strchr(host,':');
    if(colon) length=(int)(colon-host);
    n+=varint(packet+n,length);
    SDL_memcpy(packet+n,host,length);
    n+=length;
    packet[n++]=port>>8;
    packet[n++]=port;
    packet[n++]=1;
    Uint8 prefix[3];
    int length_bytes=varint(prefix,n-3);
    int start=3-length_bytes;
    SDL_memcpy(packet+start,prefix,length_bytes);
    packet[n++]=1;
    packet[n++]=0;
    Uint64 deadline=SDL_GetTicks()+3000;
    if(!transfer_bytes(curl,packet+start,n-start,true,deadline)) goto done;
    unsigned size=read_varint(curl,deadline);
    if(size>128*1024 || read_varint(curl,deadline)!=0) goto done;
    unsigned bytes=read_varint(curl,deadline);
    if(!bytes || bytes>size || size!=bytes+1+varint(packet,bytes)) goto done;
    json=SDL_malloc(bytes+1);
    if(json && transfer_bytes(curl,(Uint8 *)json,bytes,false,deadline)) json[bytes]=0;
    else {
        SDL_free(json);
        json=NULL;
    }
done:
    curl_easy_cleanup(curl);
    return json;
}

static void fetch_icon(const char *host)
{
    char path[1200],temp[1220];
    icon_path(path,host);
    SDL_PathInfo info;
    SDL_Time now;
    if(SDL_GetPathInfo(path,&info) && info.size>=24 && info.size<=ICON_LIMIT &&
       SDL_GetCurrentTime(&now) && now>=info.modify_time &&
       now-info.modify_time<SDL_NS_PER_SECOND*86400) return;
    char *json=server_status(host);
    if(!json) return;
    cJSON *status=cJSON_Parse(json);
    SDL_free(json);
    const char *value=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(status,"favicon"));
    const char *prefix="data:image/png;base64,";
    if(value && !SDL_strncmp(value,prefix,SDL_strlen(prefix))) {
        Uint8 png[ICON_LIMIT];
        size_t len=decode_icon(value+SDL_strlen(prefix),png,sizeof png);
        SDL_Surface *surface=skin_decode(png,len);
        if(surface && surface->h==64) {
            SDL_snprintf(temp,sizeof temp,"%s.tmp",path);
            if(SDL_SaveFile(temp,png,len) && SDL_RenamePath(temp,path))
                SDL_AddAtomicInt(&icon_revision,1);
            else SDL_RemovePath(temp);
        }
        SDL_DestroySurface(surface);
    }
    cJSON_Delete(status);
}

static int fetch_icons(void *unused)
{
    (void)unused;
    for(int i=0;i<icon_count && !SDL_GetAtomicInt(&icon_stop);i++)
        fetch_icon(icon_hosts[i]);
    SDL_SetAtomicInt(&icon_done,1);
    return 0;
}

static void stop_icons(void)
{
    if(!icon_thread) return;
    SDL_SetAtomicInt(&icon_stop,1);
    SDL_WaitThread(icon_thread,NULL);
    icon_thread=NULL;
    SDL_free(icon_hosts);
    icon_hosts=NULL;
}

static void update_icons(void)
{
    int revision=SDL_GetAtomicInt(&icon_revision);
    if(revision!=displayed_revision) {
        clear_icons();
        displayed_revision=revision;
    }
    if(icon_thread && !servers.queued) SDL_SetAtomicInt(&icon_stop,1);
    if(icon_thread && SDL_GetAtomicInt(&icon_done)) stop_icons();
    if(!icons_enabled || !*data_root || icon_thread || !servers.count || servers.queued) return;
    char dir[1200];
    SDL_snprintf(dir,sizeof dir,"%sserver-icons",data_root);
    if(!SDL_CreateDirectory(dir)) return;
    icon_hosts=SDL_calloc(servers.count,sizeof *icon_hosts);
    if(!icon_hosts) return;
    icon_count=0;
    for(int i=0;i<servers.count;i++) {
        const char *host=servers.rows[i].host;
        if(valid_server_address(host)) SDL_strlcpy(icon_hosts[icon_count++],host,260);
    }
    SDL_SetAtomicInt(&icon_stop,0);
    SDL_SetAtomicInt(&icon_done,0);
    icon_thread=SDL_CreateThread(fetch_icons,"Server icons",NULL);
    servers.queued=icon_thread!=NULL;
    if(!icon_thread) {
        SDL_free(icon_hosts);
        icon_hosts=NULL;
    }
}
