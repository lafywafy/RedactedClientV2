#include "skins.h"
#include <string.h>

// Java stores an uncompressed big-endian NBT compound. Keep unknown fields,
// hidden direct connections and other servers byte-for-byte when editing.
enum { PAGE_SIZE=11, MAX_SERVERS=4096, FILE_LIMIT=16*1024*1024 };
typedef struct {
    size_t start,end,ip_tag,ip,after_ip,name_tag,name,after_name,icon,after_icon;
    const Uint8 *source;
    char host[260];
    bool hidden,encoded;
} Server;
typedef struct { const Uint8 *data; size_t pos,len; } Reader;
typedef struct {
    Uint8 *bytes;
    size_t len,list,tail;
    Server *rows;
    int count,total,page;
    SDL_PathInfo info;
    bool exists,failed,queued;
    Uint64 next;
    SDL_Texture *icons[PAGE_SIZE];
    bool decoded[PAGE_SIZE];
} ServerList;
static ServerList servers;
static SDL_PathInfo watched[2];
static bool present[2];
static int editing_row=-1;
static char join_host[260];
const char *selected_server(void) { return join_host; }

static bool advance(Reader *r,size_t n)
{
    if(n>r->len-r->pos) return false;
    r->pos+=n;
    return true;
}

static unsigned number(Reader *r,int n)
{
    unsigned v=0;
    if(!advance(r,n)) return SDL_MAX_UINT32;
    for(int i=n;i;i--) v=v*256+r->data[r->pos-i];
    return v;
}

static bool payload(Reader *r,unsigned type,int depth)
{
    static const int width[]={0,1,2,4,8,4,8};
    if(depth>32 || !type || type>12) return false;
    if(type<=6) return advance(r,width[type]);
    if(type==10) {
        for(;;) {
            unsigned tag=number(r,1);
            if(!tag) return true;
            if(tag>12 || !advance(r,number(r,2)) || !payload(r,tag,depth+1)) return false;
        }
    }
    if(type==9) {
        unsigned tag=number(r,1),n=number(r,4);
        if(n>r->len-r->pos || tag>12) return false;
        while(n--) if(!payload(r,tag,depth+1)) return false;
        return true;
    }
    unsigned n=number(r,type==8?2:4);
    return n<=FILE_LIMIT && advance(r,n*(type==11?4:type==12?8:1));
}

static bool compound(Reader *r,ServerList *list,Server *row)
{
    for(;;) {
        size_t start=r->pos;
        unsigned type=number(r,1);
        if(!type) return true;
        unsigned n=number(r,2);
        if(type>12 || !advance(r,n)) return false;
        const Uint8 *key=r->data+r->pos-n;
        size_t value=r->pos;
        if(!row && n==7 && !SDL_memcmp(key,"servers",7)) {
            if(type!=9 || list->list) return false;
            list->list=value;
            unsigned tag=number(r,1),count=number(r,4);
            if(count>MAX_SERVERS || (tag!=10 && (count || tag))) return false;
            list->total=(int)count;
            list->rows=SDL_calloc(count+1,sizeof(Server));
            if(!list->rows) return false;
            unsigned hidden=count;
            for(unsigned i=0;i<count;i++) {
                Server item={.start=r->pos,.source=r->data};
                if(!compound(r,list,&item)) return false;
                item.end=r->pos;
                if(!item.hidden && item.ip) list->rows[list->count++]=item;
                else list->rows[--hidden]=item;
            }
            list->tail=r->pos;
            continue;
        }
        if(!payload(r,type,0)) return false;
        if(!row) continue;
        if(type==8 && n==2 && !SDL_memcmp(key,"ip",2)) {
            size_t len=r->pos-value-2;
            if(row->ip || len>=sizeof row->host || memchr(r->data+value+2,0,len)) return false;
            SDL_memcpy(row->host,r->data+value+2,len);
            row->ip_tag=start;
            row->ip=value;
            row->after_ip=r->pos;
        } else if(type==8 && n==4 && !SDL_memcmp(key,"name",4)) {
            if(row->name) return false;
            row->name_tag=start;
            row->name=value;
            row->after_name=r->pos;
        } else if((type==7 || type==8) && n==4 && !SDL_memcmp(key,"icon",4)) {
            row->encoded=type==8;
            row->icon=start;
            row->after_icon=r->pos;
        } else if(type==1 && n==6 && !SDL_memcmp(key,"hidden",6)) row->hidden=r->data[value]!=0;
    }
}

static void clear_icons(void)
{
    for(int i=0;i<PAGE_SIZE;i++) {
        SDL_DestroyTexture(servers.icons[i]);
        servers.icons[i]=NULL;
        servers.decoded[i]=false;
    }
}

static void free_servers(void)
{
    clear_icons();
    SDL_free(servers.rows);
    SDL_free(servers.bytes);
    SDL_zero(servers);
}

static const Uint8 blank[]={10,0,0,9,0,7,'s','e','r','v','e','r','s',10,0,0,0,0,0};

static void server_path(char *path,int index)
{
    if(index==2) SDL_snprintf(path,1200,"%sserver-sync.dat",data_root);
    else SDL_snprintf(path,1200,"%sinstances/%s/servers.dat",data_root,versions[index]);
}

static bool load_list(ServerList *list,int index)
{
    char path[1200];
    server_path(path,index);
    list->exists=SDL_GetPathInfo(path,&list->info);
    if(list->exists) {
        if(list->info.size>FILE_LIMIT || list->info.type!=SDL_PATHTYPE_FILE) return false;
        list->bytes=SDL_LoadFile(path,&list->len);
    } else {
        list->bytes=SDL_malloc(sizeof blank);
        if(list->bytes) SDL_memcpy(list->bytes,blank,sizeof blank);
        list->len=sizeof blank;
    }
    Reader r={list->bytes,0,list->len};
    return r.data && number(&r,1)==10 && advance(&r,number(&r,2)) &&
        compound(&r,list,NULL) && list->list && r.pos==r.len;
}

static void release_list(ServerList *list)
{
    SDL_free(list->bytes);
    SDL_free(list->rows);
    SDL_zero(*list);
}

static bool unchanged(const ServerList *list,int index)
{
    char path[1200];
    server_path(path,index);
    SDL_PathInfo info;
    bool exists=SDL_GetPathInfo(path,&info);
    if(exists!=list->exists) return false;
    if(!exists) return true;
    if(info.size!=list->len) return false;
    size_t len;
    void *bytes=SDL_LoadFile(path,&len);
    bool same=bytes && len==list->len && !SDL_memcmp(bytes,list->bytes,len);
    SDL_free(bytes);
    return same;
}

static void refresh_servers(void);

static size_t decode_icon(const char *text,Uint8 *decoded,size_t capacity)
{
    const Uint8 *png=(const Uint8 *)text;
    size_t len=SDL_strlen(text);
    const char *alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned bits=0,acc=0;
    size_t used=0;
    for(size_t i=0;i<len && png[i]!='=';i++) {
        if(SDL_isspace(png[i])) continue;
        const char *p=SDL_strchr(alphabet,png[i]);
        if(!p || !png[i]) return 0;
        acc=(acc<<6)|(unsigned)(p-alphabet);
        bits+=6;
        if(used>=capacity) return 0;
        if(bits>=8) { bits-=8; decoded[used++]=(Uint8)(acc>>bits); }
    }
    return used;
}

#include "server_icons.inc"

static SDL_Texture *server_icon(SDL_Renderer *renderer,int slot,Server *row)
{
    if(servers.decoded[slot]) return servers.icons[slot];
    servers.decoded[slot]=true;
    SDL_Surface *s=NULL;
    char path[1200];
    icon_path(path,row->host);
    SDL_PathInfo info;
    if(*data_root && SDL_GetPathInfo(path,&info) && info.size<=ICON_LIMIT) {
        size_t len;
        void *png=SDL_LoadFile(path,&len);
        if(png) s=skin_decode(png,len);
        SDL_free(png);
    }
    if(!s && row->icon) {
        size_t offset=row->icon+7+(row->encoded?2:4);
        const Uint8 *png=servers.bytes+offset;
        size_t len=row->after_icon-offset;
        if(row->encoded) {
            Uint8 decoded[49152];
            char *text=SDL_strndup((const char *)png,len);
            if(text) s=skin_decode(decoded,decode_icon(text,decoded,sizeof decoded));
            SDL_free(text);
        } else s=skin_decode(png,len);
    }
    if(s) {
        SDL_Texture *t=SDL_CreateTextureFromSurface(renderer,s);
        if(t) SDL_SetTextureScaleMode(t,SDL_SCALEMODE_NEAREST);
        servers.icons[slot]=t;
        SDL_DestroySurface(s);
    }
    return servers.icons[slot];
}

static void put_string(Uint8 *out,size_t *pos,const char *s)
{
    size_t n=SDL_strlen(s);
    out[(*pos)++]=(Uint8)(n>>8);
    out[(*pos)++]=(Uint8)n;
    SDL_memcpy(out+*pos,s,n);
    *pos+=n;
}

#include "server_sync.inc"
