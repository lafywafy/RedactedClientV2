// The short-lived device code never enters the shared text cache.
static SDL_Texture *device_label;
static SDL_FRect device_buttons[3];
static Uint64 copied_until;
static int device_press;
static bool device_active(void)
{
    return worker && SDL_GetAtomicInt(&session.device_ready) && !SDL_GetAtomicInt(&session.cancel);
}
static void clear_device_prompt(void)
{
    SDL_DestroyTexture(device_label);
    device_label=NULL;
    copied_until=0;
    device_press=0;
    SDL_zero(device_buttons);
}
static int device_hit(float x,float y)
{
    SDL_FPoint point={x,y};
    for(int i=0;i<3;i++) if(SDL_PointInRectFloat(&point,&device_buttons[i])) return i+1;
    return 0;
}
static bool device_event(SDL_Window *w,const SDL_Event *e)
{
    if(!device_active()) return false;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) device_press=0;
    int action=0;
    if(e->type==SDL_EVENT_KEY_DOWN) {
        if(!e->key.repeat && e->key.key==SDLK_ESCAPE) action=1;
        if(!e->key.repeat && e->key.key==SDLK_RETURN) action=2;
        if(!e->key.repeat && e->key.key==SDLK_C && (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))) action=3;
    } else if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        if(e->button.button!=SDL_BUTTON_LEFT) return true;
        if(e->button.y<bar_height && !device_press) return false;
        int hit=device_hit(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) device_press=hit;
        else {
            if(device_press==hit) action=hit;
            device_press=0;
        }
    } else return e->type==SDL_EVENT_MOUSE_WHEEL || e->type==SDL_EVENT_TEXT_INPUT;
    if(action==1) login(w);
    if(action==2 && !SDL_OpenURL(session.verification_uri))
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Open Microsoft",session.verification_uri,w);
    if(action==3 && device_active()) {
        if(SDL_SetClipboardText(session.user_code)) copied_until=SDL_GetTicks()+2000;
        else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Copy code","Could not access the clipboard. Enter the code manually.",w);
    }
    return true;
}
static void draw_device_prompt(int width,int bar,int height,float density,float mx,float my)
{
    float scale=SDL_min(bar/52.f,SDL_min(width/460.f,height/286.f));
    if(scale<=0) return;
    SDL_SetRenderDrawColor(canvas,0,0,0,155);
    SDL_RenderFillRect(canvas,&(SDL_FRect){0,bar,width,height});
    pixel_scale=scale;
    SDL_SetRenderScale(canvas,scale,scale);
    float x=SDL_roundf(width/scale/2-210),y=SDL_roundf((bar+height/2.f)/scale-126);
    box(x,y,420,252,11,0x444449);
    box(x+1,y+1,418,250,10,0x19191d);
    label("Microsoft device sign-in",x,y+30,20,ink,420,true);
    label("On your phone or computer, visit",x,y+61,14,body,420,true);
    label(session.verification_uri,x,y+85,16,ink,420,true);
    box(x+46,y+105,328,52,7,rail);
    if(!device_label) device_label=caption(canvas,session.user_code,50);
    if(device_label) {
        float s=SDL_min(.5f,192.f/device_label->w);
        float w=device_label->w*s,h=device_label->h*s;
        SDL_RenderTexture(canvas,device_label,NULL,&(SDL_FRect){x+155-w/2,y+131-h/2,w,h});
    }
    label("Enter this code only on Microsoft's site. Keep it private.",x,y+178,13,sub,420,true);
    float u=scale/density;
    device_buttons[2]=(SDL_FRect){(x+264)*u,(y+114)*u,101*u,34*u};
    bool copied=SDL_GetTicks()<copied_until;
    box(x+264,y+114,101,34,6,device_hit(mx,my)==3?0x43434a:raised);
    label(copied?"Copied!":"Copy code",x+264,y+131,14,ink,101,true);
    for(int i=0;i<2;i++) {
        float bx=x+46+i*130,bw=i?198:120;
        device_buttons[i]=(SDL_FRect){bx*u,(y+199)*u,bw*u,35*u};
        bool hot=device_hit(mx,my)==i+1;
        box(bx,y+199,bw,35,6,i?(hot?0xffffff:ink):(hot?raised:panel));
        label(i?"Open Microsoft":"Cancel",bx,y+216,14,i?rail:ink,bw,true);
    }
    SDL_SetRenderScale(canvas,1,1);
}

// The active profile already owns a texture. Other skins are decoded at most
// once per opening, and only for accounts that scroll into view.
enum { MENU_W=264, MENU_TOP=39, MENU_ROW=44, MENU_GAP=13, MENU_ACTION=38 };
static struct {
    bool open;
    float x,y,unit;
    int first,visible,pressed,cursor;
    struct { bool loaded; SDL_Texture *texture; } heads[SDL_arraysize(parked)];
} account_menu;

static void close_account_menu(void)
{
    for(int i=0;i<SDL_arraysize(parked);i++)
        SDL_DestroyTexture(account_menu.heads[i].texture);
    SDL_zero(account_menu);
}

static void open_account_menu(void)
{
    if(page==SETTINGS) editing(0);
    account_menu.open=true;
    account_menu.pressed=account_menu.cursor=-1;
}

// Logical rows are the active account (if any), parked accounts, Add and Sign out.
// The actions stay pinned below the list even in a minimum-size window.
static int account_row(float x,float y)
{
    if(!account_menu.visible) return -1;
    x=x/account_menu.unit-account_menu.x;
    y=y/account_menu.unit-account_menu.y-MENU_TOP;
    if(x<7 || x>=MENU_W-7 || y<0) return -1;
    float list_h=MENU_ROW*account_menu.visible;
    if(y<list_h) return account_menu.first+(int)(y/MENU_ROW);
    y-=list_h+MENU_GAP;
    if(y<0 || y>=MENU_ACTION*(1+account)) return -1;
    return parked_count+account+(int)(y/MENU_ACTION);
}

static void pick_account(SDL_Window *w,int row)
{
    int i=row-account;
    close_account_menu();
    if(i<0) return;
    if(i<parked_count) account_action(w,SWITCH_USER+i);
    else if(i==parked_count && !account_limit()) account_action(w,ADD);
    else if(i==parked_count+1 && account) account_action(w,SIGN_OUT);
}

static bool account_menu_event(SDL_Window *w,const SDL_Event *e)
{
    if(!account_menu.open) return false;
    int count=parked_count+account;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST || !can_change_account()) {
        close_account_menu();
        return false;
    }
    if(e->type==SDL_EVENT_MOUSE_WHEEL) {
        int step=e->wheel.y>0?-1:e->wheel.y<0?1:0;
        if(e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED) step=-step;
        account_menu.first=SDL_clamp(account_menu.first+step,0,count-account_menu.visible);
        account_menu.cursor=account_menu.pressed=-1;
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_MOTION) {
        account_menu.cursor=-1;
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        int row=account_row(e->button.x,e->button.y);
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            int b=button_at(e->button.x,e->button.y);
            if(b && b!=LOGIN) { close_account_menu(); return false; }
            account_menu.pressed=row;
        } else if(row<0) close_account_menu();
        else if(row==account_menu.pressed && e->button.button==SDL_BUTTON_LEFT) pick_account(w,row);
        else account_menu.pressed=-1;
        return true;
    }
    if(e->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode key=e->key.key;
        if(key==SDLK_ESCAPE || key==SDLK_F11) {
            close_account_menu();
            return key!=SDLK_F11;
        }
        if(key==SDLK_UP || key==SDLK_DOWN || key==SDLK_TAB) {
            int step=key==SDLK_UP || (key==SDLK_TAB && (e->key.mod&SDL_KMOD_SHIFT))?-1:1;
            int row=account_menu.cursor;
            if(row<0) row=account_menu.first+account-1;
            row=SDL_clamp(row+step,0,count+account);
            account_menu.cursor=row;
            if(row<count && account_menu.visible)
                account_menu.first=SDL_clamp(account_menu.first,row-account_menu.visible+1,row);
        }
        if((key==SDLK_RETURN || key==SDLK_KP_ENTER || key==SDLK_SPACE) &&
           !e->key.repeat && account_menu.cursor>=0) pick_account(w,account_menu.cursor);
        return true;
    }
    return e->type==SDL_EVENT_TEXT_INPUT;
}

static void draw_head(SDL_Texture *atlas,float cx,float cy,float size)
{
    SDL_FRect dst={SDL_roundf(cx-size/2),SDL_roundf(cy-size/2),size,size};
    // Both classic and modern atlases have the face and hat at these UVs.
    bool compact_head=atlas && atlas->w==16;
    SDL_FRect src={compact_head?0:8,compact_head?0:8,8,8};
    SDL_RenderTexture(canvas,atlas?atlas:skin,&src,&dst);
    src.x=compact_head?8:40;
    if(atlas) SDL_RenderTexture(canvas,atlas,&src,&dst);
}

static void draw_account_menu(int width,float bar,int scene_height,float density,float mx,float my)
{
    int count=parked_count+account;
    float scale=SDL_min(bar/52.f,scene_height/240.f);
    if(scale<=0) return;
    SDL_SetRenderScale(canvas,scale,scale);
    pixel_scale=scale;
    account_menu.unit=scale/density;
    float x=account_menu.x=SDL_roundf(width/scale)-MENU_W-12;
    float y=account_menu.y=SDL_roundf(bar/scale)+6;
    int fixed=MENU_TOP+MENU_GAP+MENU_ACTION*(1+account)+7;
    int visible=account_menu.visible=SDL_clamp((int)((scene_height/scale-fixed-14)/MENU_ROW),1,count);
    account_menu.first=SDL_min(account_menu.first,count-visible);
    int hot=account_menu.cursor>=0?account_menu.cursor:account_row(mx,my);
    float h=fixed+visible*MENU_ROW;
    Uint32 highlight=tint(0xff636a,prefs.accent);
    box(x-1,y+3,MENU_W+2,h+1,11,0x0d0d10);
    box(x,y,MENU_W,h,10,0x404045);
    box(x+1,y+1,MENU_W-2,h-2,9,0x19191d);
    label("Accounts",x+18,y+21,14,sub,MENU_W-36,false);
    y+=MENU_TOP;
    for(int j=0;j<visible;j++) {
        int row=account_menu.first+j,i=row-account;
        float cy=y+MENU_ROW*(j+.5f);
        bool active=i<0;
        if(hot==row || active)
            box(x+7,cy-21,MENU_W-14,42,6,hot==row?raised:tint(0x392225,prefs.accent));
        if(!active && !account_menu.heads[i].loaded) {
            SDL_Surface *image=skin_decode(parked[i].skin_png,parked[i].skin_size);
            account_menu.heads[i].texture=profile_texture(canvas,image?image:load_head(parked[i].id));
            account_menu.heads[i].loaded=true;
        }
        draw_head(active?(profile_skin?profile_skin:cached_head):account_menu.heads[i].texture,x+30,cy,24);
        label(active?java_name:parked[i].name,x+54,cy,15,ink,MENU_W-(active?100:75),false);
        if(active) mark(IC_CHECK,x+MENU_W-38,cy,19,highlight);
    }
    if(count>visible) {
        float step=visible*MENU_ROW/(float)count;
        box(x+MENU_W-5,y+step*account_menu.first,3,step*visible,1,muted);
    }
    y+=visible*MENU_ROW;
    box(x+15,y+6,MENU_W-30,1,0,border);
    y+=MENU_GAP;
    for(int j=0;j<=account;j++) {
        float cy=y+MENU_ACTION*(j+.5f);
        bool full=!j && account_limit();
        if(hot==count+j && !full) box(x+7,cy-19,MENU_W-14,38,6,raised);
        mark(j?IC_SIGN_OUT:IC_PLUS,x+20,cy,20,full?muted:j?body:highlight);
        label(j?"Sign out":full?"10 account limit reached":"Add account",x+54,cy,14,
              full?muted:j?body:ink,MENU_W-70,false);
    }
    SDL_SetRenderScale(canvas,1,1);
}

// Only the UI thread touches parked accounts, disk cache and SDL textures.
// Match by UUID again after each download in case a row moved or was removed.
static bool poll_heads(void)
{
    bool updated=false;
    if(head_worker) {
        if(!SDL_GetAtomicInt(&head_job.done)) return false;
        SDL_WaitThread(head_worker,NULL);
        head_worker=NULL;
        for(int i=0;i<parked_count;i++) {
            Account *a=&parked[i];
            if(a->token || SDL_strcmp(a->id,head_job.id)) continue;
            SDL_Surface *s=skin_decode(head_job.skin_png,head_job.skin_size);
            if(s) {
                save_head(a,s);
                SDL_DestroySurface(s);
                SDL_DestroyTexture(account_menu.heads[i].texture);
                SDL_zero(account_menu.heads[i]);
                updated=true;
            }
            break;
        }
        auth_clear(&head_job);
    }
    if(head_count) {
        SDL_strlcpy(head_job.id,head_queue[--head_count],sizeof head_job.id);
        head_worker=SDL_CreateThread(fetch_public_skin,"Profile skin",&head_job);
    }
    return updated;
}
