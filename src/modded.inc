// Read executable metadata only from the upstream repositories. Instance
// files supply version identifiers, never command lines or download URLs.
typedef struct { char *bytes; size_t length; } Metadata;
static size_t read_metadata(char *src,size_t size,size_t n,void *opaque) {
    Metadata *m=opaque;
    size_t count=size*n;
    if(count>8*1024*1024-m->length) return 0;
    char *buf=SDL_realloc(m->bytes,m->length+count+1);
    if(!buf) return 0;
    m->bytes=buf;
    memcpy(buf+m->length,src,count);
    m->length+=count;
    buf[m->length]=0;
    return count;
}
static char *metadata(Setup *s,const char *url) {
    if(!s->curl || strncmp(url,"https://",8) || SDL_GetAtomicInt(&s->game->cancel)) return NULL;
    Metadata m={0};
    curl_easy_setopt(s->curl,CURLOPT_URL,url);
    curl_easy_setopt(s->curl,CURLOPT_WRITEFUNCTION,read_metadata);
    curl_easy_setopt(s->curl,CURLOPT_WRITEDATA,&m);
    CURLcode rc=curl_easy_perform(s->curl);
    curl_easy_setopt(s->curl,CURLOPT_WRITEFUNCTION,write_file);
    if(rc==CURLE_OK) return m.bytes;
    SDL_free(m.bytes);
    return NULL;
}
static cJSON *remote_json(Setup *s,const char *url) {
    char *text=metadata(s,url);
    cJSON *doc=text?cJSON_Parse(text):NULL;
    SDL_free(text);
    return doc;
}
static bool release_manifest(Setup *s,const char *path,const char *prior) {
    cJSON *root=remote_json(s,"https://piston-meta.mojang.com/mc/game/version_manifest_v2.json");
    cJSON *version;
    bool ok=false;
    cJSON_ArrayForEach(version,get(root,"versions")) {
        if(strcmp(str(version,"id"),s->game->version)) continue;
        ok=fetch(s->game,s->curl,path,prior,str(version,"url"),str(version,"sha1"));
        break;
    }
    cJSON_Delete(root);
    return ok;
}
static bool runtime_for_release(Setup *s,cJSON *version) {
    Installation *g=s->game;
    int major=g->java_major;
    if(major==8 || major==25) {
        if((major==8)!=(!strcmp(g->version,"1.8"))) g->java_home[0]=0;
        return install_java(s,major==8);
    }
    const char *component=str(get(version,"javaVersion"),"component");
    if(!safe(component) || strchr(component,'/')) return false;
    cJSON *root=remote_json(s,"https://piston-meta.mojang.com/v1/products/java-runtime/2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json");
    cJSON *list=get(get(root,RUNTIME25),component);
    cJSON *manifest=get(cJSON_GetArrayItem(list,0),"manifest");
    char runtime[128],path[1200];
    bool ok=fmt(runtime,"runtime/%s/%s",RUNTIME25,component) &&
        fmt(path,"%s/%s.json",s->root,runtime) &&
        fetch(g,s->curl,path,NULL,str(manifest,"url"),str(manifest,"sha1"));
    cJSON_Delete(root);
    if(!ok) return false;
    root=read_json(path);
    ok=batch_files(s,get(root,"files"),runtime);
    cJSON_Delete(root);
    return ok && fmt(g->java,"%s/%s/" JAVA_BIN,s->root,runtime) && SDL_GetPathInfo(g->java,NULL);
}
static bool maven_path(const char *coordinate,char *path,size_t capacity) {
    char name[512];
    if(!fmt(name,"%s",coordinate)) return false;
    char *ext=strchr(name,'@');
    if(ext) *ext++=0;
    else ext="jar";
    char *artifact=strchr(name,':');
    if(!artifact) return false;
    *artifact++=0;
    char *version=strchr(artifact,':');
    if(!version) return false;
    *version++=0;
    char *classifier=strchr(version,':');
    if(classifier) *classifier++=0;
    for(char *p=name;*p;p++) if(*p=='.') *p='/';
    int len=SDL_snprintf(path,capacity,"%s/%s/%s/%s-%s%s%s.%s",name,artifact,version,artifact,version,
                         classifier?"-":"",classifier?classifier:"",ext);
    return len>0 && (size_t)len<capacity && safe(path) && !strchr(path,':');
}
static bool loader_artifact(Setup *s,cJSON *lib,bool classpath) {
    Installation *g=s->game;
    cJSON *artifact=get(get(lib,"downloads"),"artifact");
    const char *name=str(lib,"name"),*url=str(artifact,"url"),*hash=str(artifact,"sha1");
    char relative[700],path[1200],source[1200],checksum[1400];
    if(!maven_path(name,relative,sizeof relative) || !fmt(path,"%s/%s",g->libraries,relative)) return false;
    if(!*url) {
        const char *base=str(lib,"url");
        if(!*base) base="https://libraries.minecraft.net/";
        // Legacy Forge lists these Scala modules under a retired mirror alias.
        // Preserve the local classpath and fetch both JAR and hash from Central.
        if(!strcmp(base,"https://maven.minecraftforge.net/") &&
           (!strcmp(name,"org.scala-lang:scala-parser-combinators_2.11:1.0.1") ||
            !strcmp(name,"org.scala-lang:scala-xml_2.11:1.0.2"))) {
            if(!fmt(source,"https://repo.maven.apache.org/maven2/org/scala-lang/modules/%s",
                    relative+strlen("org/scala-lang/"))) return false;
        } else if(!fmt(source,"%s%s%s",base,base[strlen(base)-1]=='/'?"":"/",relative)) return false;
        url=source;
    }
    if(!*hash) hash=str(lib,"sha1");
    char *sidecar=NULL;
    if(!*hash) {
        if(!fmt(checksum,"%s.sha1",url)) return false;
        sidecar=metadata(s,checksum);
        if(!sidecar) {
            SDL_Log("Could not retrieve loader checksum for %s",name);
            return false;
        }
        sidecar[strcspn(sidecar," \t\r\n")]=0;
        hash=sidecar;
    }
    bool ok=fetch(g,s->curl,path,NULL,url,hash);
    SDL_free(sidecar);
    if(!ok) {
        SDL_Log("Could not verify loader artifact %s",name);
        return false;
    }
    if(strstr(name,":installer")) return fmt(g->forge_installer,"%s",path);
    return !classpath || append_cp(g,path);
}
static bool load_component(Setup *s,const char *uid,const char *build,bool mappings) {
    char url[512];
    if(!*build || strlen(build)>90 || strspn(build,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+._-")!=strlen(build) ||
        strstr(build,"..")) return false;
    Installation *g=s->game;
    // Fabric's per-game profile includes intermediary only on releases that need it.
    bool fabric=!strcmp(uid,"net.fabricmc.fabric-loader");
    if(fabric) {
        if(!fmt(url,"https://meta.fabricmc.net/v2/versions/loader/%s/%s/profile/json",g->version,build)) return false;
    } else if(!fmt(url,"https://meta.prismlauncher.org/v1/%s/%s.json",uid,build)) return false;
    cJSON *doc=remote_json(s,url);
    bool ok;
    if(fabric) {
        char expected[160];
        ok=fmt(expected,"fabric-loader-%s-%s",build,g->version) &&
            !strcmp(str(doc,"id"),expected) && !strcmp(str(doc,"inheritsFrom"),g->version) &&
            cJSON_GetArraySize(get(doc,"libraries"))>0;
    } else ok=!strcmp(str(doc,"uid"),uid) && !strcmp(str(doc,"version"),build);
    if(ok && !mappings) {
        const char *main=str(doc,"mainClass");
        ok=*main && fmt(g->main_class,"%s",main);
        const char *args=str(doc,"minecraftArguments");
        const char *extra=strstr(args,"--launchTarget ");
        const char *fml=strstr(args,"--fml.");
        if(fml && (!extra || fml<extra)) extra=fml;
        if(extra) ok=ok && fmt(g->loader_args,"%s",extra);
        else if(get(doc,"+tweakers")) {
            const char *tweak=cJSON_GetStringValue(cJSON_GetArrayItem(get(doc,"+tweakers"),0));
            ok=ok && tweak && fmt(g->loader_args,"--tweakClass %s",tweak);
        }
    }
    for(int pass=0;ok && pass<2;pass++) {
        cJSON *list=get(doc,pass?"mavenFiles":"libraries"),*lib;
        stage(g,LIBRARIES,cJSON_GetArraySize(list));
        cJSON_ArrayForEach(lib,list) {
            if(allowed(lib) && !loader_artifact(s,lib,!pass)) { ok=false; break; }
            SDL_AddAtomicInt(&g->count,1);
        }
    }
    cJSON_Delete(doc);
    return ok;
}
// Quilt publishes mapping requirements separately from the loader libraries.
// The component endpoint also covers pairs without a generated profile.json.
static bool quilt_mappings(Setup *s,const char *build) {
    char url[512],loader[160],mapping[128];
    const char *game=s->game->version;
    if(!fmt(url,"https://meta.quiltmc.org/v3/versions/loader/%s/%s",game,build) ||
       !fmt(loader,"org.quiltmc:quilt-loader:%s",build) ||
       !fmt(mapping,"net.fabricmc:intermediary:%s",game)) return false;
    cJSON *doc=remote_json(s,url);
    cJSON *intermediary=get(doc,"intermediary");
    bool required=intermediary!=NULL;
    bool ok=!strcmp(str(get(doc,"loader"),"maven"),loader) &&
        !strcmp(str(get(get(doc,"launcherMeta"),"mainClass"),"client"),s->game->main_class) &&
        (!required || !strcmp(str(intermediary,"maven"),mapping));
    cJSON_Delete(doc);
    return ok && (!required || load_component(s,"net.fabricmc.intermediary",game,true));
}
static bool prepare_loader(Setup *s) {
    Installation *g=s->game;
    char path[1200];
    if(!fmt(path,"%s/instances/%s/instance.json",s->root,g->instance_id) ||
       !fmt(g->libraries,"%s/libraries",s->root)) return false;
    cJSON *profile=read_json(path);
    const char *loader=str(profile,"loader");
    const char *uid=NULL;
    const char *build=str(profile,"build");
    bool quilt=!strcmp(loader,"Quilt");
    if(!strcmp(loader,"Fabric")) uid="net.fabricmc.fabric-loader";
    if(quilt) uid="org.quiltmc.quilt-loader";
    if(!strcmp(loader,"Forge")) uid="net.minecraftforge";
    if(!strcmp(loader,"NeoForge")) uid="net.neoforged";
    bool ok=uid && !strcmp(str(profile,"minecraft"),g->version) &&
        load_component(s,uid,build,false) && (!quilt || quilt_mappings(s,build));
    cJSON_Delete(profile);
    return ok;
}
