// A previous common list distinguishes a deletion from a newly added server.
// Each instance retains its private tags, including version-specific icons.
static const Server *find_server(const ServerList *list,const char *host)
{
    for(int i=0;i<list->count;i++)
        if(!SDL_strcasecmp(list->rows[i].host,host)) return &list->rows[i];
    return NULL;
}

static bool same_name(const Server *a,const Server *b)
{
    size_t length=a->after_name-a->name;
    return length==b->after_name-b->name &&
        (!length || !SDL_memcmp(a->source+a->name,b->source+b->name,length));
}

static bool same_list(const ServerList *a,const ServerList *b)
{
    if(a->count!=b->count) return false;
    for(int i=0;i<a->count;i++)
        if(SDL_strcmp(a->rows[i].host,b->rows[i].host) ||
           !same_name(&a->rows[i],&b->rows[i])) return false;
    return true;
}

static int merge_lists(ServerList lists[3],const Server **result)
{
    const ServerList *base=&lists[2];
    // A missing file can mean an instance was reinstalled. Only an explicit
    // empty list represents removing every saved server.
    if(!lists[0].exists || !lists[1].exists) {
        const ServerList *available=lists[0].exists?&lists[0]:&lists[1];
        for(int i=0;i<available->count;i++) result[i]=&available->rows[i];
        return available->count;
    }
    bool changed[2]={!same_list(&lists[0],base),!same_list(&lists[1],base)};
    int first=changed[0]!=changed[1]?changed[1]:prefs.version_index;
    if(!base->exists && lists[1-first].info.modify_time>lists[first].info.modify_time)
        first=1-first;
    const ServerList *primary=&lists[first],*other=&lists[1-first];
    int count=0;
    for(int i=0;i<primary->count;i++) {
        const Server *row=&primary->rows[i];
        const Server *old=find_server(base,row->host);
        const Server *peer=find_server(other,row->host);
        if(old && !peer && same_name(row,old)) continue;
        if(old && peer && same_name(row,old)) row=peer;
        result[count++]=row;
    }
    for(int i=0;i<other->count;i++) {
        const Server *row=&other->rows[i];
        if(find_server(primary,row->host)) continue;
        const Server *old=find_server(base,row->host);
        if(!old || !same_name(old,row)) result[count++]=row;
    }
    return count;
}

static void copy_span(Uint8 *out,size_t *pos,const Uint8 *source,size_t start,size_t end)
{
    SDL_memcpy(out+*pos,source+start,end-start);
    *pos+=end-start;
}

static void write_row(Uint8 *out,size_t *pos,const Server *row,const Server *local)
{
    out[(*pos)++]=8;
    put_string(out,pos,"name");
    if(row->name) copy_span(out,pos,row->source,row->name,row->after_name);
    else put_string(out,pos,row->host);
    out[(*pos)++]=8;
    put_string(out,pos,"ip");
    put_string(out,pos,row->host);
    if(local) {
        for(size_t i=local->start;i<local->end-1;) {
            if(local->name && i==local->name_tag) i=local->after_name;
            else if(i==local->ip_tag) i=local->after_ip;
            else if(i==local->icon && SDL_strcasecmp(local->host,row->host)) i=local->after_icon;
            else out[(*pos)++]=local->source[i++];
        }
    }
    out[(*pos)++]=0;
}

static const Server *local_entry(const ServerList *list,const Server *row)
{
    if(row->source==list->bytes) return row;
    const Server *local=find_server(list,row->host);
    if(!local && row->source==servers.bytes && editing_row>=0)
        local=find_server(list,servers.rows[editing_row].host);
    return local;
}

static bool write_list(const ServerList *list,int index,const Server **rows,int count)
{
    int total=count+list->total-list->count;
    if(total>MAX_SERVERS) return false;
    size_t capacity=list->len;
    for(int i=0;i<count;i++) {
        const Server *local=local_entry(list,rows[i]);
        if(local) capacity+=local->end-local->start;
        capacity+=rows[i]->after_name-rows[i]->name+600;
        if(capacity>FILE_LIMIT*2) return false;
    }
    Uint8 *out=SDL_malloc(capacity);
    if(!out) return false;
    size_t pos=0;
    copy_span(out,&pos,list->bytes,0,list->list);
    out[pos++]=10;
    for(int i=3;i>=0;i--) out[pos++]=(Uint8)(total>>(8*i));
    for(int i=0;i<count;i++) {
        const Server *row=rows[i];
        const Server *local=local_entry(list,row);
        write_row(out,&pos,row,local);
    }
    for(int i=list->total-1;i>=list->count;i--)
        copy_span(out,&pos,list->bytes,list->rows[i].start,list->rows[i].end);
    copy_span(out,&pos,list->bytes,list->tail,list->len);
    char path[1200],temp[1220],dir[1200];
    server_path(path,index);
    SDL_snprintf(temp,sizeof temp,"%s.launcher.tmp",path);
    SDL_snprintf(dir,sizeof dir,"%sinstances/%s",data_root,versions[index<2?index:0]);
    bool ok=pos<=FILE_LIMIT && (index==2 || SDL_CreateDirectory(dir)) &&
        SDL_SaveFile(temp,out,pos) && unchanged(list,index) && SDL_RenamePath(temp,path);
    if(!ok) SDL_RemovePath(temp);
    SDL_free(out);
    return ok;
}

static bool matches_rows(const ServerList *list,const Server **rows,int count)
{
    if(list->count!=count) return false;
    for(int i=0;i<count;i++)
        if(SDL_strcmp(list->rows[i].host,rows[i]->host) || !same_name(&list->rows[i],rows[i])) return false;
    return true;
}

static bool sync_lists(ServerList lists[3],const Server **rows,int count)
{
    for(int i=0;i<2;i++) {
        if(count+lists[i].total-lists[i].count>MAX_SERVERS || !unchanged(&lists[i],i)) return false;
    }
    for(int i=0;i<3;i++) {
        if(matches_rows(&lists[i],rows,count)) continue;
        if(!write_list(&lists[i],i,rows,count)) return false;
    }
    return true;
}

static bool load_lists(ServerList lists[3])
{
    for(int i=0;i<3;i++) if(!load_list(&lists[i],i)) return false;
    return true;
}

static void release_lists(ServerList lists[3])
{
    for(int i=0;i<3;i++) release_list(&lists[i]);
}

static bool disk_changed(void)
{
    for(int i=0;i<2;i++) {
        char path[1200];
        server_path(path,i);
        SDL_PathInfo info={0};
        if(SDL_GetPathInfo(path,&info)!=present[i] || info.size!=watched[i].size ||
           info.modify_time!=watched[i].modify_time) return true;
    }
    return false;
}

static void refresh_servers(void)
{
    if(editing || !*data_root || SDL_GetTicks()<servers.next) return;
    servers.next=SDL_GetTicks()+750;
    if(servers.bytes && !servers.failed && !disk_changed()) return;
    ServerList lists[3]={0};
    const Server **rows=NULL;
    bool ok=load_lists(lists);
    if(ok) {
        rows=SDL_calloc(lists[0].count+lists[1].count+1,sizeof *rows);
        ok=rows!=NULL;
    }
    if(ok) {
        int count=merge_lists(lists,rows);
        ok=sync_lists(lists,rows,count);
    }
    SDL_free(rows);
    release_lists(lists);
    if(!ok) {
        if(!servers.bytes && !load_list(&servers,prefs.version_index)) servers.count=0;
        servers.failed=true;
        return;
    }
    int page=servers.page;
    free_servers();
    servers.failed=!load_list(&servers,prefs.version_index);
    if(servers.failed) servers.count=0;
    servers.page=SDL_min(page,SDL_max(0,servers.count-1)/PAGE_SIZE);
    servers.next=SDL_GetTicks()+750;
    for(int i=0;i<2;i++) {
        char path[1200];
        server_path(path,i);
        SDL_zero(watched[i]);
        present[i]=SDL_GetPathInfo(path,&watched[i]);
    }
}

void sync_server_board(void)
{
    servers.next=0;
    refresh_servers();
}

static const char *save_server(bool remove)
{
    if(!*data_root || servers.failed) return "Cannot sync server lists";
    if(!remove) for(int i=0;i<servers.count;i++)
        if(i!=editing_row && !SDL_strcasecmp(address,servers.rows[i].host)) return "Server already saved";
    ServerList lists[3]={0};
    const Server **rows=SDL_calloc(servers.count+1,sizeof *rows);
    if(!rows || !load_lists(lists) || !same_list(&lists[0],&servers) || !same_list(&lists[1],&servers)) {
        SDL_free(rows);
        release_lists(lists);
        servers.next=0;
        return "List changed in game. Press Esc and retry";
    }
    Server replacement={0};
    SDL_strlcpy(replacement.host,address,sizeof replacement.host);
    if(editing_row>=0) {
        const Server *old=&servers.rows[editing_row];
        replacement=*old;
        SDL_strlcpy(replacement.host,address,sizeof replacement.host);
        if(old->name && old->after_name-old->name==old->after_ip-old->ip &&
           !SDL_memcmp(old->source+old->name,old->source+old->ip,old->after_ip-old->ip))
            replacement.name=replacement.after_name=0;
    }
    int count=0;
    for(int i=0;i<servers.count;i++) {
        if(i!=editing_row) rows[count++]=&servers.rows[i];
        else if(!remove) rows[count++]=&replacement;
    }
    if(editing_row<0) rows[count++]=&replacement;
    bool ok=sync_lists(lists,rows,count);
    SDL_free(rows);
    release_lists(lists);
    servers.next=0;
    servers.failed=true;
    if(!ok) return "Could not sync both instances. Press Esc and retry";
    if(editing_row<0) servers.page=servers.count/PAGE_SIZE;
    return NULL;
}
