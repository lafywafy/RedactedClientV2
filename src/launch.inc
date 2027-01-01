// Only the UI thread reads the verified account after the login worker joins.
// The installer never receives credentials or changes UI state.
static Installation installation;
static SDL_Thread *installer;
static bool pending_play;
static HookProcess *before;
static bool hook_started;
static bool exit_after_game;
static char owner[33];

static void shutdown_install(void)
{
    if(before) {
        release_hook(before);
        before=NULL;
    }
    if(installer) {
        SDL_SetAtomicInt(&installation.cancel,1);
        SDL_WaitThread(installer,NULL);
        installer=NULL;
    }
}

static void request_play(SDL_Window *w,PlayRequest request)
{
    if(game_running()) return;
    if(task==JAVA8 || task==JAVA25 || task==CLEAN) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Play","Wait for storage cleanup or Java installation to finish.",w);
        return;
    }
    if(installer) {
        SDL_SetAtomicInt(&installation.cancel,1);
        return;
    }
    if(pending_play) {
        pending_play=false;
        if(worker) SDL_SetAtomicInt(&session.cancel,1);
        return;
    }
    // Keep a Quick Join address tied to this request through asynchronous sign-in.
    SDL_zero(installation);
    SDL_strlcpy(installation.instance_id,prefs.instance_id,sizeof installation.instance_id);
    SDL_strlcpy(installation.game_version,selected_version(),sizeof installation.game_version);
    installation.version=installation.game_version;
    if(request==PLAY_JOIN) {
        const char *server=selected_server();
        if(!valid_server_address(server)) return;
        SDL_strlcpy(installation.server,server,sizeof installation.server);
    }
    if(!worker && !account) {
        login(w);
        if(!worker) return;
    }
    pending_play=true;
    play_status("Signing in...",-1,true);
}

static bool update_launch(SDL_Window *w)
{
    bool running=game_running();
    poll_game(w);
    if(running && !game_running()) {
        sync_server_board();
        if(exit_after_game) { SDL_Event event={.type=SDL_EVENT_QUIT}; SDL_PushEvent(&event); }
        play_status("",-1,false);
        return true;
    }
    if(pending_play && !worker) {
        pending_play=false;
        if(!account || !session.token) {
            play_status("",-1,false);
            return true;
        }
        hook_started=false;
        SDL_strlcpy(installation.java_home,prefs.field[SDL_strcmp(installation.version,"1.8")?J25_PATH:J8_PATH],sizeof installation.java_home);
        SDL_strlcpy(owner,session.id,sizeof owner);
        installer=SDL_CreateThread(prepare_game,"Minecraft installer",&installation);
        if(!installer) {
            play_status("",-1,false);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Play","Could not start the installer.",w);
            return true;
        }
    }
    if(!installer) {
        if(!worker && !game_running()) play_status("",-1,false);
        return false;
    }
    bool cancel=SDL_GetAtomicInt(&installation.cancel)!=0;
    if(!SDL_GetAtomicInt(&installation.done) || worker) {
        const char *labels[]={"Preparing","Libraries","Assets","Java","Starting"};
        int step=SDL_GetAtomicInt(&installation.stage);
        int total=SDL_GetAtomicInt(&installation.total),count=SDL_GetAtomicInt(&installation.count);
        int progress=total?SDL_min(100,count*100/total):-1;
        char info[64];
        if(progress<0) SDL_snprintf(info,sizeof info,"%s...",labels[step]);
        else SDL_snprintf(info,sizeof info,"%s  %d%%",labels[step],progress);
        play_status(cancel?"Canceling...":worker?"Refreshing...":info,progress,!cancel);
        return false;
    }
    if(!cancel && !installation.error && !hook_started && *prefs.field[PRE]) {
        hook_started=true;
        before=run_hook(prefs.field[PRE]);
        if(!before) installation.error="Could not start the pre-launch command.";
    }
    if(before) {
        int code=0;
        if(!cancel && !poll_hook(before,&code)) {
            play_status("Pre-launch...",-1,true);
            return false;
        }
        release_hook(before);
        before=NULL;
        if(code) installation.error="The pre-launch command failed.";
    }
    SDL_WaitThread(installer,NULL);
    installer=NULL;
    play_status("",-1,false);
    if(cancel) return true;
    const char *error=installation.error;
    if(!error && (!account || SDL_strcmp(owner,session.id) || SDL_GetTicks()>=session.expires))
        error="Your session changed. Sign in again to play.";
    if(!error) sync_server_board();
    if(!error && !start_game(&installation,&session)) error="Could not start Java. Check the runtime and game directory.";
    if(error) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Could not launch Minecraft",error,w);
    else {
        play_status("Running",-1,false);
        if(prefs.close && !close_window(w)) {
            if(*prefs.field[POST] || prefs.gpu) { SDL_HideWindow(w); exit_after_game=true; }
            else { SDL_Event event={.type=SDL_EVENT_QUIT}; SDL_PushEvent(&event); }
        }
    }
    return true;
}
