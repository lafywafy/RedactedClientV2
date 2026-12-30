// Settings share the top-bar event loop, the account worker and the live player renderer.
enum { GENERAL,RUNTIMES,DISK,APPEARANCE,MINECRAFT,ACCOUNTS,HISTORY };
static const char *sections[]={"Launcher","Java","Storage","Appearance","Minecraft","Accounts","Changelog"};
static const char *keywords[]={"discord rpc start maximized system tray close keep open instance forest ambience sound audio volume",
    "install manager detect files folder refresh runtimes","cleanup space cache assets downloads libraries",
    "theme color accent black white","fullscreen resolution memory jvm arguments environment variables pre launch wrapper post exit command gpu",
    "skin microsoft login accounts","changes updates release notes"};
enum { BACK=1,SAVE,CANCEL,SEARCH,RPC,MAX_START,TRAY,ON_PLAY,FULL,GPU,MANAGER,DETECT_FILES,FOLDER,
       RESCAN,CLEANUP,ADD,STOP,INSTALL8,INSTALL25,RESET_JAVA,RESET_SIZE,SIGN_OUT,
       CLOSE_ON_PLAY,GPU_INTEGRATED,GPU_DEDICATED,CLEAR_SEARCH,SCROLL_HANDLE,AMBIENCE,NAV=30,INPUT=50,
       STYLE=70,EXPAND=90,SWITCH_USER=100,REMOVE_USER=130,USE_HOME=160 };
static Preferences draft;
static float scroll,max_scroll,unit,left,span,top,bottom,mousex,mousey;
int launcher_volume(void) { return page==SETTINGS?draft.ambience:prefs.ambience; }
static float volume_start,volume_width;
static void set_volume(float x) {
    float position=SDL_clamp((x/unit-volume_start)/volume_width,0.f,1.f);
    draft.ambience=(int)SDL_roundf(position*100);
}
static int section,focus,down,expanded,nhits;
static bool manager,all_selected,adding;
static int switch_back=-1;
static float thumb_y,thumb_h,drag_offset;
static char search[1024],notice[150];
static SDL_Renderer *canvas;
static SDL_Window *host;
static Uint32 accent;
static struct { int action; SDL_FRect rect; } targets[320];
static Uint32 folder_event;
static bool clipping;
#include "settings_icons.inc"
typedef struct { char *key; int size; SDL_Texture *texture; } Glyph;
static Glyph cache[180];
static int cache_index;
static TTF_Font *fonts[3];

static void clear_masks(void);
static void clear_labels(void) {
    clear_masks();
    for(int i=0;i<180;i++) {
        SDL_DestroyTexture(cache[i].texture);
        SDL_free(cache[i].key);
        SDL_zero(cache[i]);
    }
    clear_marks();
    for(int i=0;i<3;i++) { TTF_CloseFont(fonts[i]); fonts[i]=NULL; }
}
static void shutdown_options(void) {
    stop_scan();
    clear_labels();
    for(int i=0;i<parked_count;i++) auth_clear(&parked[i]);
    if(before) SDL_DestroyProcess(before);
}
static void remove_user(int i) {
    auth_clear(&parked[i]);
    parked[i]=parked[--parked_count];
    SDL_zero(parked[parked_count]);
}
static void activate_user(SDL_Window *w,int i) {
    Account old=session;
    session=parked[i];
    parked[i]=old;
    if(!account) remove_user(i);
    if(!session.token) {
        reset_skin();
        wardrobe_profile_changed();
        java_name[0]=0;
        start_account(w);
        return;
    }
    account=changed=true;
    apply_profile(SDL_GetRenderer(w),&session);
    wardrobe_profile_changed();
    if(SDL_GetTicks()>=session.renew) start_account(w);
    else if(!session.temporary) select_saved_account(session.id);
}
void restore_accounts(SDL_Window *w) {
    int active;
    parked_count=saved_accounts(parked,SDL_arraysize(parked),&active);
    if(active>=0) activate_user(w,active);
    // The active profile already downloads its skin during normal sign-in.
    for(int i=0;i<parked_count;i++)
        SDL_strlcpy(head_queue[head_count++],parked[i].id,sizeof head_queue[0]);
}
static void poll_options(SDL_Window *w) {
    int was=task;
    check_inventory(w);
    if(was && !task && page==SETTINGS) {
        if(section==DISK && was!=STORAGE && was!=CLEAN) scan(STORAGE,&draft);
        if(section==RUNTIMES && (was==STORAGE || was==CLEAN)) scan(REFRESH,&draft);
    }
    if(worker) return;
    // A Play request made during sign-in must not launch as the previous user
    // when a canceled or failed switch restores that session.
    if(!account && (adding || switch_back>=0)) pending_play=false;
    if(switch_back>=0) {
        int previous=switch_back;
        switch_back=-1;
        if(!account && previous<parked_count) activate_user(w,previous);
        if(worker) return;
    }
    if(adding && !account && parked_count) activate_user(w,parked_count-1);
    adding=false;
    if(!account || worker) return;
    bool duplicate=false;
    for(int i=parked_count-1;i>=0;i--) {
        if(SDL_strcasecmp(parked[i].id,session.id)) continue;
        duplicate=true;
        remove_user(i);
    }
    if(session.fresh_login) {
        session.fresh_login=false;
        char message[320];
        if(duplicate) SDL_snprintf(message,sizeof message,
            "Microsoft signed you into %s again. This Minecraft profile is already saved.\n\n"
            "Choose Add account again and enter the Microsoft account for a different Java profile.",java_name);
        else SDL_snprintf(message,sizeof message,"Added %s. You now have %d of %d accounts in the launcher.",
                          java_name,parked_count+1,MAX_ACCOUNTS);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,duplicate?"Account already added":"Account added",message,w);
    }
}
static void SDLCALL chosen_folder(void *data,const char *const *files,int filter) {
    if(!files || !files[0]) return;
    SDL_Event e={.type=folder_event};
    e.user.data1=SDL_strdup(files[0]);
    if(!SDL_PushEvent(&e)) SDL_free(e.user.data1);
}
static void editing(int id) {
    focus=id; all_selected=false;
    if(id) SDL_StartTextInput(host);
    else SDL_StopTextInput(host);
}
static void navigate(int i) {
    section=i; scroll=max_scroll=0; manager=false; nhits=down=0;
    notice[0]=0; search[0]=0; editing(0);
    if(i==RUNTIMES) scan(REFRESH,&draft);
    if(i==DISK) scan(STORAGE,&draft);
}
void open_options(SDL_Window *w,int index) {
    host=w;
    if(!folder_event) folder_event=SDL_RegisterEvents(1);
    draft=prefs; page=SETTINGS;
    navigate(SDL_clamp(index,0,6));
}
static void leave_options(void) {
    editing(0);
    clear_labels();
    // Drop preview palettes. Home only needs the selected terrain texture.
    destroy_clearing();
    page=HOME;
}
static void say(const char *s) { SDL_strlcpy(notice,s,sizeof notice); }
static bool can_change_account(void) {
    return !worker && !installer && !pending_play && !wardrobe_uploading();
}
// Both Settings and the top bar use the same session handoff and recovery path.
static void account_action(SDL_Window *w,int id) {
    if(id==ADD && worker) { login(w); return; }
    if(!can_change_account()) {
        if(id==ADD) say("Cannot add another account right now.");
        return;
    }
    if(id==ADD) {
        if(account_limit()) { say("Limit of 10 accounts reached."); return; }
        int method=choose_sign_in(w);
        if(method==SIGN_IN_CANCEL) return;
        if(account) {
            parked[parked_count++]=session;
            SDL_zero(session);
            stop_account();
            adding=true;
        }
        session.browser_login=method==SIGN_IN_BROWSER;
        start_account(w);
    } else if(id==SIGN_OUT) {
        if(account) login(w);
    } else if(id>=REMOVE_USER) {
        int i=id-REMOVE_USER;
        if(i<parked_count) {
            if(forget_profile(parked[i].id)) remove_user(i);
            else say("Could not remove the saved login. Check your keyring.");
        }
    } else if(id>=SWITCH_USER && id-SWITCH_USER<parked_count) {
        int i=id-SWITCH_USER;
        if(account && (!parked[i].token || SDL_GetTicks()>=parked[i].renew)) switch_back=i;
        activate_user(w,i);
    }
}
static void choose(int id) {
    editing(0); notice[0]=0;
    if(id>=USE_HOME) {
        if(id-USE_HOME>=inventory.count) return;
        Runtime *v=&inventory.items[id-USE_HOME];
        if(v->major==8 || v->major==25) {
            SDL_strlcpy(draft.field[v->major==8?J8_PATH:J25_PATH],v->home,1024);
            say("Runtime selected. Save to use it.");
        } else say("These instances require Java 8 or 25.");
    } else if(id>=SWITCH_USER || id==ADD || id==SIGN_OUT) account_action(host,id);
    else if(id>=EXPAND) expanded=expanded==id-EXPAND?-1:id-EXPAND;
    else if(id>=STYLE) draft.accent=id-STYLE;
    else if(id>=INPUT || id==SEARCH) editing(id);
    else if(id>=NAV) navigate(id-NAV);
    else switch(id) {
    case SAVE:
        for(int i=0;i<=MEMORY;i++) {
            const char *s=draft.field[i];
            if(!*s || SDL_strlen(s)>6 || strspn(s,"0123456789")!=SDL_strlen(s) ||
               SDL_atoi(s)<(i==MEMORY?256:1) || SDL_atoi(s)>(i==MEMORY?524288:32768)) {
                say("Check memory and resolution in Minecraft settings."); return;
            }
        }
        if(!save_settings(&draft)) { say("Could not save settings in AppData."); return; }
        prefs=draft; leave_options(); break;
    case CANCEL: case BACK: leave_options(); break;
    case RPC: draft.discord=!draft.discord; break;
    case MAX_START: draft.maximized=!draft.maximized; break;
    case TRAY: draft.tray=!draft.tray; break;
    case ON_PLAY: case CLOSE_ON_PLAY: draft.close=id==CLOSE_ON_PLAY; break;
    case CLEAR_SEARCH: search[0]=0; scroll=0; editing(SEARCH); break;
    case FULL: draft.fullscreen=!draft.fullscreen; break;
    case GPU: draft.gpu=0; break;
    case GPU_INTEGRATED: draft.gpu=1; break;
    case GPU_DEDICATED: draft.gpu=2; break;
    case MANAGER: manager=!manager; scroll=0; break;
    case DETECT_FILES: scan(DETECT,&draft); break;
    case FOLDER: SDL_ShowOpenFolderDialog(chosen_folder,NULL,host,NULL,false); break;
    case RESET_SIZE: {
        Preferences d; defaults(&d,host);
        for(int i=0;i<2;i++) SDL_strlcpy(draft.field[i],d.field[i],1024);
        break;
    }
    case RESET_JAVA: draft.field[J8_PATH][0]=draft.field[J25_PATH][0]=0; break;
    case RESCAN: scan(section==DISK?STORAGE:REFRESH,&draft); break;
    case STOP: SDL_SetAtomicInt(&job.cancel,1); break;
    case CLEANUP: case INSTALL8: case INSTALL25:
        if(installer || game_running() || pending_play || task) { say("Wait for active work to finish."); break; }
        if(id==CLEANUP) {
            const SDL_MessageBoxButtonData buttons[]={{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"Cancel"},{0,1,"Clean up"}};
            SDL_MessageBoxData dialog={SDL_MESSAGEBOX_INFORMATION,host,"Clean up downloads",
                "Remove interrupted downloads from V2 assets, libraries and runtimes?",2,buttons,NULL};
            int answer=0;
            if(!SDL_ShowMessageBox(&dialog,&answer) || answer!=1) break;
        }
        scan(id==CLEANUP?CLEAN:id==INSTALL8?JAVA8:JAVA25,&draft); break;
    }
}
static int target_at(float x,float y) {
    SDL_FPoint point={x/unit,y/unit};
    for(int i=nhits-1;i>=0;i--) if(SDL_PointInRectFloat(&point,&targets[i].rect)) return targets[i].action;
    return 0;
}
static bool section_matches(int i) {
    return SDL_strcasestr(sections[i],search) || SDL_strcasestr(keywords[i],search);
}
static bool options_event(SDL_Window *w,const SDL_Event *e) {
    if(folder_event && e->type==folder_event) {
        if(page==SETTINGS && e->user.data1 && !task) {
            int n=inventory.count;
            add_home(&inventory,e->user.data1);
            if(n!=inventory.count) scroll=max_scroll;
            say(n==inventory.count?"Already listed or invalid Java home.":"Folder added. Select the runtime below.");
        }
        SDL_free(e->user.data1); return true;
    }
    if(page!=SETTINGS) return false;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) down=0;
    if(down==AMBIENCE) {
        if(e->type==SDL_EVENT_MOUSE_MOTION) {
            set_volume(e->motion.x);
            return true;
        }
        if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_LEFT) {
            set_volume(e->button.x);
            down=0;
            return true;
        }
    }
    if(down==SCROLL_HANDLE) {
        if(e->type==SDL_EVENT_MOUSE_MOTION) {
            float track=bottom-top-thumb_h;
            if(track>0) scroll=max_scroll*SDL_clamp((e->motion.y/unit-top-drag_offset)/track,0.f,1.f);
            return true;
        }
        if(e->type==SDL_EVENT_MOUSE_BUTTON_UP) { down=0; return true; }
    }
    if(section==ACCOUNTS && !*search) model_event(e);
    if(e->type==SDL_EVENT_MOUSE_WHEEL) {
        scroll=SDL_clamp(scroll-e->wheel.y*52,0,max_scroll); return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        if(e->button.button!=SDL_BUTTON_LEFT) return true;
        if(!unit) return true;
        if(e->button.y<bar_height) {
            int b=button_at(e->button.x,e->button.y);
            if(b>=FIRST_TAB || b==LOGO || (b==LOGIN && !account && !parked_count)) {
                if(e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
                    if(b==LOGIN) navigate(ACCOUNTS);
                    else { leave_options(); if(b>=FIRST_TAB) select_tab(b-FIRST_TAB,false); }
                }
                return true;
            }
            return false;
        }
        int id=target_at(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            down=id;
            if(id==AMBIENCE) {
                editing(0);
                set_volume(e->button.x);
            }
            if(id==SCROLL_HANDLE) {
                drag_offset=e->button.y/unit-thumb_y;
                if(drag_offset<0 || drag_offset>thumb_h) {
                    scroll=SDL_clamp(scroll+(drag_offset<0?-1:1)*(bottom-top),0.f,max_scroll);
                    down=0;
                }
            }
        }
        else { if(down==id) choose(id); down=0; }
        return true;
    }
    char *value=focus==SEARCH?search:focus>=INPUT?draft.field[focus-INPUT]:NULL;
    if(e->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode k=e->key.key;
        if(k==SDLK_F11) return false;
        if(k==SDLK_K && (e->key.mod&SDL_KMOD_CTRL)) {
            editing(SEARCH); all_selected=true; return true;
        }
        if(k==SDLK_ESCAPE) {
            if(*search) { search[0]=0; editing(0); scroll=0; }
            else leave_options();
        } else if(k==SDLK_RETURN) {
            if(focus==SEARCH && *search) {
                for(int i=0;i<7;i++) if(section_matches(i)) { navigate(i); break; }
            } else editing(0);
        }
        else if(k==SDLK_S && (e->key.mod&SDL_KMOD_CTRL)) choose(SAVE);
        else if(value) {
            if(k==SDLK_A && (e->key.mod&SDL_KMOD_CTRL)) all_selected=true;
            if(k==SDLK_BACKSPACE || k==SDLK_DELETE) {
                size_t n=SDL_strlen(value);
                if(value==search) scroll=0;
                if(all_selected) value[0]=0;
                else if(n) { do { n--; } while(n && (value[n]&192)==128); value[n]=0; }
                all_selected=false;
            }
            if(k==SDLK_V && (e->key.mod&SDL_KMOD_CTRL)) {
                char *s=SDL_GetClipboardText();
                if(s && !strpbrk(s,"\r\n")) {
                    if(all_selected) value[0]=0;
                    SDL_strlcat(value,s,1024);
                    if(value==search) scroll=0;
                    all_selected=false;
                }
                SDL_free(s);
            }
        } else if(k==SDLK_PAGEDOWN || k==SDLK_PAGEUP) scroll=SDL_clamp(scroll+(k==SDLK_PAGEUP?-260:260),0,max_scroll);
        return true;
    }
    if(value && e->type==SDL_EVENT_TEXT_INPUT) {
        if(all_selected) value[0]=0;
        all_selected=false;
        SDL_strlcat(value,e->text.text,1024);
        if(value==search) scroll=0;
        return true;
    }
    return false;
}

#include "settings_view.inc"
