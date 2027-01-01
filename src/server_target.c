#ifdef _WIN32
#include <winsock2.h>
#include <windns.h>
#else
#include <arpa/nameser.h>
#include <resolv.h>
#endif
#include "game.h"
#include <string.h>

// Java uses a Minecraft SRV record for addresses without an explicit port.
int server_target(char target[260])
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
