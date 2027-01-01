// Read only the ZIP index and the manifest and image entries. Large mod
// archives stay on disk and no files are extracted into the instance.
typedef struct {
    SDL_IOStream *file;
    Uint8 *entries;
    size_t count,offset;
} JarIndex;

static bool read_at(SDL_IOStream *file,Sint64 offset,void *buffer,size_t size) {
    return SDL_SeekIO(file,offset,SDL_IO_SEEK_SET)==offset && SDL_ReadIO(file,buffer,size)==size;
}
static bool index_jar(JarIndex *jar) {
    Sint64 length=SDL_GetIOSize(jar->file);
    if(length<22 || length>SDL_MAX_UINT32) return false;
    Uint8 tail[65557];
    size_t size=(size_t)SDL_min(length,(Sint64)sizeof tail);
    if(!read_at(jar->file,length-size,tail,size)) return false;
    size_t end=size-22;
    while(u32(tail+end)!=0x06054b50 || end+22+u16(tail+end+20)!=size) {
        if(!end) return false;
        end--;
    }
    const Uint8 *record=tail+end;
    size_t bytes=u32(record+12);
    jar->offset=u32(record+16);
    jar->count=u16(record+10);
    if(!jar->count || bytes>16*MB || bytes<46*jar->count || u32(record+4) ||
       (Uint64)jar->offset+bytes>length-size+end) return false;
    jar->entries=SDL_malloc(bytes);
    if(!jar->entries || !read_at(jar->file,jar->offset,jar->entries,bytes)) return false;
    size_t pos=0;
    for(size_t i=0;i<jar->count;i++) {
        const Uint8 *entry=jar->entries+pos;
        if(bytes-pos<46 || u32(entry)!=0x02014b50) return false;
        pos+=46+u16(entry+28)+u16(entry+30)+u16(entry+32);
        if(pos>bytes) return false;
    }
    return true;
}
static Uint8 *jar_file(JarIndex *jar,const char *name,size_t limit,size_t *size) {
    while(*name=='/') name++;
    size_t len=strlen(name);
    const Uint8 *entry=jar->entries;
    for(size_t i=0;i<jar->count;i++) {
        if(u16(entry+28)!=len || SDL_strncasecmp((const char *)entry+46,name,len)) {
            entry+=46+u16(entry+28)+u16(entry+30)+u16(entry+32);
            continue;
        }
        Uint8 header[30];
        size_t pos=u32(entry+42),packed=u32(entry+20),raw=u32(entry+24);
        if(!raw || raw>limit || packed>limit+4096 || (u16(entry+8)&1) ||
           pos>jar->offset || jar->offset-pos<30 || !read_at(jar->file,pos,header,30) ||
           u32(header)!=0x04034b50 || u16(header+8)!=u16(entry+10)) return NULL;
        pos+=30+u16(header+26)+u16(header+28);
        if(pos>jar->offset || packed>jar->offset-pos) return NULL;
        Uint8 *payload=SDL_malloc(packed);
        Uint8 *out=payload && read_at(jar->file,pos,payload,packed)?inflate_entry(payload,entry):NULL;
        SDL_free(payload);
        if(size) *size=raw;
        return out;
    }
    return NULL;
}

static void json_mod_info(const char *text,ModInfo *info,char *icon) {
    cJSON *root=cJSON_Parse(text);
    cJSON *mod=root;
    if(item(root,"modList")) mod=item(root,"modList");
    if(cJSON_IsArray(mod)) mod=cJSON_GetArrayItem(mod,0);
    if(item(mod,"quilt_loader")) mod=item(mod,"quilt_loader");
    cJSON *metadata=item(mod,"metadata");
    if(!metadata) metadata=mod;
    copy_to(info->id,field(mod,"id"));
    if(!*info->id) copy_to(info->id,field(mod,"modid"));
    copy_to(info->version,field(mod,"version"));
    copy_to(info->name,field(metadata,"name"));
    cJSON *image=item(metadata,"icon");
    if(cJSON_IsObject(image)) {
        int best=SDL_MAX_SINT32;
        cJSON *option;
        each(option,image) {
            int pixels=SDL_atoi(option->string);
            int score=pixels>=64?pixels:4096-pixels;
            if(score<best && cJSON_IsString(option)) {
                best=score;
                image=option;
            }
        }
    }
    SDL_strlcpy(icon,cJSON_IsString(image)?value(image):field(metadata,"logoFile"),512);
}

// Forge and NeoForge declare the primary mod before dependency tables.
static void forge_mod_info(char *text,ModInfo *info,char *icon) {
    bool in_mod=false;
    char *next=NULL;
    for(char *line=SDL_strtok_r(text,"\r\n",&next);line;line=SDL_strtok_r(NULL,"\r\n",&next)) {
        line+=strspn(line," \t");
        if(*line=='[') {
            if(in_mod) break;
            in_mod=starts_with(line,"[[mods]]");
            continue;
        }
        if(!in_mod || *line=='#') continue;
        size_t key=strcspn(line," \t=");
        char *s=line+key;
        s+=strspn(s," \t");
        if(*s!='=') continue;
        *s++=0;
        line[key]=0;
        s+=strspn(s," \t");
        if(*s!='"' && *s!='\'') continue;
        char quote=*s++;
        char *end=strchr(s,quote);
        if(!end) continue;
        *end=0;
        if(!strcmp(line,"displayName")) copy_to(info->name,s);
        else if(!strcmp(line,"modId")) copy_to(info->id,s);
        else if(!strcmp(line,"version")) copy_to(info->version,s);
        else if(!strcmp(line,"logoFile")) SDL_strlcpy(icon,s,512);
    }
}

static SDL_Surface *jar_icon(JarIndex *jar,const char *path) {
    size_t size=0;
    Uint8 *data=jar_file(jar,path,2*MB,&size);
    if(!data) return NULL;
    SDL_Surface *original=NULL,*small=NULL;
    if(size>=24 && !memcmp(data,"\x89PNG\r\n\x1a\n",8) &&
        SDL_Swap32(u32(data+16))<=2048 && SDL_Swap32(u32(data+20))<=2048) {
        SDL_IOStream *stream=SDL_IOFromConstMem(data,size);
        if(stream) {
            original=IMG_LoadPNG_IO(stream);
            SDL_CloseIO(stream);
        }
    }
    SDL_free(data);
    if(original) {
        small=SDL_ScaleSurface(original,64,64,SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(original);
    }
    return small;
}
void read_mod_info(const char *path,ModInfo *info) {
    JarIndex jar={.file=SDL_IOFromFile(path,"rb")};
    if(!jar.file) return;
    if(index_jar(&jar)) {
        char icon[512]="";
        const char *manifests[]={"quilt.mod.json","fabric.mod.json","META-INF/neoforge.mods.toml","META-INF/mods.toml","mcmod.info"};
        for(size_t i=0;i<SDL_arraysize(manifests);i++) {
            char *text=(char *)jar_file(&jar,manifests[i],512*1024,NULL);
            if(!text) continue;
            if(ends_with(manifests[i],".toml")) forge_mod_info(text,info,icon);
            else json_mod_info(text,info,icon);
            SDL_free(text);
            if(*info->name || *info->id) break;
        }
        if(strstr(info->version,"${")) info->version[0]=0;
        if(strstr(info->name,"${")) info->name[0]=0;
        if(*icon) info->icon=jar_icon(&jar,icon);
        // Some Forge mods ship a logo without declaring logoFile.
        const char *paths[]={"icon.png","logo.png","%s-icon.png","assets/%s/icon.png",
            "assets/%s/logo.png","assets/%s/%s-icon.png","assets/%s/textures/icon.png",
            "assets/%s/%s.png","assets/%s/textures/logo.png","%s.png"};
        for(size_t i=0;!info->icon && i<SDL_arraysize(paths);i++) {
            if(i>=2 && !*info->id) break;
            SDL_snprintf(icon,sizeof icon,paths[i],info->id,info->id);
            info->icon=jar_icon(&jar,icon);
        }
    }
    SDL_free(jar.entries);
    SDL_CloseIO(jar.file);
}
