// Relative paths only, including on Windows where aliases, device names,
// alternate streams and trailing dots/spaces have special meaning.
static bool safe_path(const char *path) {
    if(!*path || strlen(path)>700 || strpbrk(path,"\\:*?\"<>|")) return false;
    int depth=0;
    for(const char *part=path;;) {
        size_t n=strcspn(part,"/");
        if(!n || n>240 || part[n-1]=='.' || part[n-1]==' ' || ++depth>32) return false;
        for(size_t k=0;k<n;k++) if((unsigned char)part[k]<32) return false;
        size_t base=strcspn(part,"./ ");
        if(base==3 && (!SDL_strncasecmp(part,"con",3) || !SDL_strncasecmp(part,"prn",3) ||
           !SDL_strncasecmp(part,"aux",3) || !SDL_strncasecmp(part,"nul",3))) return false;
        if(base==4 && (!SDL_strncasecmp(part,"com",3) || !SDL_strncasecmp(part,"lpt",3)) &&
           part[3]>='0' && part[3]<='9') return false;
        if(!part[n]) return true;
        part+=n+1;
    }
}
static bool destination(Context *c,const char *name,char *out) {
    if(!safe_path(name)) return fail(c,"Unsafe path in modpack.");
    SDL_snprintf(out,2048,"%s/%s",c->game,name);
    char *slash=strrchr(out,'/');
    *slash=0;
    bool ok=SDL_CreateDirectory(out);
    *slash='/';
    return ok || fail(c,"Cannot create a pack directory.");
}
static Uint16 u16(const Uint8 *p) { return p[0]|(p[1]<<8); }
static Uint32 u32(const Uint8 *p) { return u16(p)|((Uint32)u16(p+2)<<16); }

static Uint8 *unpack_file(const Uint8 *data,size_t limit,const Uint8 *entry) {
    size_t off=u32(entry+42),packed=u32(entry+20),raw=u32(entry+24);
    if(off>limit || limit-off<30 || u32(data+off)!=0x04034b50 || raw>128*MB) return NULL;
    const Uint8 *local=data+off;
    off+=30+u16(local+26)+u16(local+28);
    if(off>limit || packed>limit-off || u16(local+26)!=u16(entry+28) ||
       memcmp(local+30,entry+46,u16(entry+28)) || u16(local+8)!=u16(entry+10)) return NULL;
    Uint8 *out=SDL_malloc(raw+1);
    if(!out) return NULL;
    bool ok=false;
    if(u16(entry+10)==0 && packed==raw) {
        memcpy(out,data+off,raw);
        ok=true;
    } else if(u16(entry+10)==8) {
        z_stream z={0};
        z.next_in=(Bytef *)(data+off);
        z.avail_in=(uInt)packed;
        z.next_out=out;
        z.avail_out=(uInt)raw+1;
        if(inflateInit2(&z,-MAX_WBITS)==Z_OK) {
            ok=inflate(&z,Z_FINISH)==Z_STREAM_END && z.total_out==raw && z.total_in==packed;
            inflateEnd(&z);
        }
    }
    if(!ok || crc32(0,out,(uInt)raw)!=u32(entry+16)) {
        SDL_free(out);
        return NULL;
    }
    out[raw]=0;
    return out;
}

static bool read_archive(Context *c,const Uint8 *data,size_t size,cJSON **manifest,const char *prefix) {
    if(!data || size<22) return false;
    size_t end=size-22;
    while(u32(data+end)!=0x06054b50 || end+22+u16(data+end+20)!=size) {
        if(!end || size-end>65557) return false;
        end--;
    }
    size_t start=u32(data+end+16),pos=start;
    int count=u16(data+end+10);
    if(!count || count>24000 || start>end || u32(data+end+12)!=end-start || u32(data+end+4)) return false;
    const char *index=c->job->plan.curse?"manifest.json":"modrinth.index.json";
    Uint64 total=0;
    for(int i=0;i<count;i++) {
        if(SDL_GetAtomicInt(&c->job->cancel) || end-pos<46) return false;
        const Uint8 *entry=data+pos;
        if(u32(entry)!=0x02014b50 || (u16(entry+8)&1)) return false;
        size_t n=u16(entry+28);
        pos+=46+n+u16(entry+30)+u16(entry+32);
        if(!n || n>700 || pos>end || memchr(entry+46,0,n)) return false;
        char name[701];
        memcpy(name,entry+46,n);
        name[n]=0;
        bool dir=name[n-1]=='/';
        if(dir) name[n-1]=0;
        unsigned kind=(u32(entry+38)>>16)&0170000;
        if(!safe_path(name) || (kind && kind!=(dir?0040000:0100000)) || (u32(entry+38)&0x400))
            return fail(c,"Unsafe path or link in modpack.");
        if(dir) continue;
        size_t len=u32(entry+24);
        total+=len;
        if(total>2048ULL*MB || len>128*MB) return fail(c,"Pack exceeds extraction limits.");
        if(!prefix) {
            if(strcmp(name,index)) continue;
            if(*manifest || len>16*MB) return false;
            Uint8 *raw=unpack_file(data,start,entry);
            if(!raw) return false;
            if(!memchr(raw,0,len) && !strstr((char *)raw,"\\u0000"))
                *manifest=cJSON_ParseWithOpts((char *)raw,NULL,true);
            SDL_free(raw);
            if(!*manifest) return false;
        } else if(starts_with(name,prefix)) {
            char path[2048];
            if(!destination(c,name+strlen(prefix),path)) return false;
            Uint8 *raw=unpack_file(data,start,entry);
            if(!raw) return false;
            bool ok=SDL_SaveFile(path,raw,len);
            SDL_free(raw);
            if(!ok) return false;
        }
    }
    return pos==end && *manifest;
}
static bool pack_loader(Context *c,cJSON *manifest) {
    InstancePlan *p=&c->job->plan;
    const char *mc,*pin="";
    if(p->curse) {
        cJSON *game=item(manifest,"minecraft"),*loader;
        mc=field(game,"version");
        if(strcmp(field(manifest,"manifestType"),"minecraftModpack") || number(manifest,"manifestVersion")!=1) return false;
        each(loader,item(game,"modLoaders")) {
            const char *id=field(loader,"id");
            size_t len=strlen(loader_id[p->loader]);
            if(!SDL_strncasecmp(id,loader_id[p->loader],len) && id[len]=='-') pin=id+len+1;
        }
    } else {
        if(number(manifest,"formatVersion")!=1 || strcmp(field(manifest,"game"),"minecraft")) return false;
        const char *keys[]={"fabric-loader","forge","neoforge","quilt-loader"};
        cJSON *deps=item(manifest,"dependencies");
        mc=field(deps,"minecraft");
        pin=field(deps,keys[p->loader]);
    }
    if(strcmp(mc,p->game) || !token(pin)) return fail(c,"Pack manifest disagrees with the chosen loader or Minecraft version.");
    return loader_profile(c,pin);
}
static bool pack_files(Context *c,cJSON *list,Graph *graph) {
    CatalogJob *j=c->job;
    if(!cJSON_IsArray(list) || cJSON_GetArraySize(list)>4096) return false;
    SDL_SetAtomicInt(&j->total,cJSON_GetArraySize(list));
    cJSON *file;
    each(file,list) {
        if(SDL_GetAtomicInt(&j->cancel)) return false;
        SDL_AddAtomicInt(&j->current,1);
        if(j->plan.curse) {
            if(cJSON_IsFalse(item(file,"required"))) continue;
            int id=number(file,"projectID"),fid=number(file,"fileID");
            if(id<=0 || fid<=0) return false;
            Project project={.curse=true};
            SDL_snprintf(project.id,sizeof project.id,"%d",id);
            SDL_snprintf(project.file,sizeof project.file,"%d",fid);
            SDL_snprintf(project.name,sizeof project.name,"CurseForge project %d",id);
            if(!enqueue(c,graph,project)) return false;
        } else {
            const char *env=field(item(file,"env"),"client");
            if(!strcmp(env,"unsupported") || !strcmp(env,"optional")) continue;
            char path[2048];
            if(!destination(c,field(file,"path"),path)) return false;
            const char *url=value(cJSON_GetArrayItem(item(file,"downloads"),0));
            if(!download(c,url,path,file_hash(file,false))) return false;
        }
    }
    return !j->plan.curse || resolve(c,graph,true);
}
static bool install_pack(Context *c,Graph *graph) {
    InstancePlan *p=&c->job->plan;
    Project *r=&p->release;
    if(!token(r->id) || !token(r->file)) return false;
    if(p->curse && !curse_distribution(c,r->id,NULL)) return false;
    cJSON *root=p->curse?api(c,CF "/mods/%s/files/%s",r->id,r->file):api(c,MR "/version/%s",r->file);
    cJSON *v=p->curse?item(root,"data"):root;
    cJSON *file=p->curse?v:primary_file(v,true);
    const char *url=field(file,p->curse?"downloadUrl":"url");
    char archive[1300];
    SDL_snprintf(archive,sizeof archive,"%s/pack.zip",c->stage);
    bool exact=p->curse?(number(v,"id")==SDL_atoi(r->file) && number(v,"modId")==SDL_atoi(r->id)):
        (!strcmp(field(v,"id"),r->file) && !strcmp(field(v,"project_id"),r->id));
    bool ok=exact && compatible(v,p->curse,p->game,p->loader) && *url && download(c,url,archive,file_hash(file,p->curse));
    cJSON_Delete(root);
    if(!ok) return fail(c,"This pack version is unavailable or distribution is blocked.");
    size_t size=0;
    Uint8 *data=SDL_LoadFile(archive,&size);
    cJSON *manifest=NULL;
    ok=read_archive(c,data,size,&manifest,NULL) && pack_loader(c,manifest);
    char prefix[260]="overrides/";
    if(ok && p->curse) {
        const char *folder=field(manifest,"overrides");
        if(*folder && (!safe_path(folder) || strlen(folder)>250)) ok=false;
        else if(*folder) SDL_snprintf(prefix,sizeof prefix,"%s/",folder);
    }
    if(ok) ok=pack_files(c,item(manifest,"files"),graph) &&
              read_archive(c,data,size,&manifest,prefix) &&
              (p->curse || read_archive(c,data,size,&manifest,"client-overrides/"));
    SDL_free(data);
    cJSON_Delete(manifest);
    SDL_RemovePath(archive);
    return ok || fail(c,"Invalid or unsupported modpack archive.");
}
