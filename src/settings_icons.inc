// Every mark uses a 24 x 24 view box. The first seven match the sidebar order.
typedef enum {
    IC_WINDOW, IC_COFFEE, IC_DRIVE, IC_BRUSH, IC_CUBE, IC_PERSON, IC_LOG,
    IC_BACK, IC_SEARCH, IC_X, IC_RIGHT, IC_DOWN, IC_CHECK, IC_PLUS,
    IC_MAXIMIZE, IC_TRAY, IC_PLAY, IC_CONTROLLER, IC_MONITOR, IC_MEMORY,
    IC_DOWNLOAD, IC_FOLDER, IC_REFRESH, IC_TRASH, IC_RESET, IC_CHIP,
    IC_SCAN, IC_ROTATE, IC_SIGN_OUT, IC_VOLUME, IC_WAND, IC_LAYERS, IC_COUNT, IC_NONE
} SettingsIcon;
static const char *const paths[IC_COUNT]={
    [IC_WAND]="M3 18L14 7L17 10L6 21Z M11 10L14 13 M6 2Q6 6 10 6Q6 6 6 10Q6 6 2 6Q6 6 6 2Z M19 2V6M17 4H21 M18 14Q18 18 22 18Q18 18 18 22Q18 18 14 18Q18 18 18 14Z",
    [IC_LAYERS]="M12 2L22 7.5L12 13L2 7.5Z M2 12L12 17.5L22 12 M2 16.5L12 22L22 16.5 M7 5L17 10.25",
    [IC_WINDOW]="M5 4.5H19Q21 4.5 21 6.5V17.5Q21 19.5 19 19.5H5Q3 19.5 3 17.5V6.5Q3 4.5 5 4.5Z M3 9H21 M8.5 9V19",
    [IC_COFFEE]="M4 9H17V14Q17 19 12 19H9Q4 19 4 14Z M17 10H19C23 10 23 16 17 16 M7 6C5 4 9 4 7 2 M12 6C10 4 14 4 12 2 M4 22H17",
    [IC_DRIVE]="M2.5 14L5.5 5.5Q6 4 7.5 4H16.5Q18 4 18.5 5.5L21.5 14 M5 12H19Q21.5 12 21.5 14.5V17.5Q21.5 20 19 20H5Q2.5 20 2.5 17.5V14.5Q2.5 12 5 12Z M6 16H6.1 M10 16H10.1",
    [IC_BRUSH]="M8 13L17.6 3.5C20 1.3 22.8 4 20.7 6.4L11 16 M8 13C4 12 4.7 18 2 19.7C6.5 21.5 11.6 20.2 11 16Z M14.8 6.3L17.8 9.3",
    [IC_CUBE]="M12 2L21 7V17L12 22L3 17V7Z M3 7L12 12L21 7 M12 12V22 M7.5 4.5L16.5 9.5V13",
    [IC_PERSON]="M16 7A4 4 0 1 1 8 7A4 4 0 1 1 16 7 M4 20C4 12 20 12 20 20",
    [IC_LOG]="M6 3H18Q20 3 20 5V19Q20 21 18 21H6Q4 21 4 19V5Q4 3 6 3Z M8 8H16 M8 12H16 M8 16H13",
    [IC_BACK]="M20 12H4 M11 5L4 12L11 19",
    [IC_SEARCH]="M16.5 10A6.5 6.5 0 1 1 3.5 10A6.5 6.5 0 1 1 16.5 10 M15 15L21 21",
    [IC_X]="M6 6L18 18 M6 18L18 6",
    [IC_RIGHT]="M9 5L16 12L9 19",
    [IC_DOWN]="M5 9L12 16L19 9",
    [IC_CHECK]="M4 12L9.5 17.5L20 6",
    [IC_PLUS]="M5 12H19 M12 5V19",
    [IC_MAXIMIZE]="M3.5 9V4.5Q3.5 3.5 4.5 3.5H9 M15 3.5H19.5Q20.5 3.5 20.5 4.5V9 M20.5 15V19.5Q20.5 20.5 19.5 20.5H15 M9 20.5H4.5Q3.5 20.5 3.5 19.5V15",
    [IC_TRAY]="M3 13L5 8 M21 13L19 8 M3 13H8L10 16H14L16 13H21V18Q21 20 19 20H5Q3 20 3 18Z M12 2V11 M8.5 7.5L12 11L15.5 7.5",
    [IC_PLAY]="M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12 M10 8L16 12L10 16Z",
    [IC_CONTROLLER]="M8 6C4 5 3 9 2 15C1 20 4 21 7.5 16H16.5C20 21 23 20 22 15C21 9 20 5 16 6Q12 7 8 6Z M6 11H10 M8 9V13 M15.5 12H15.6 M18 10H18.1",
    [IC_MONITOR]="M5 4H19Q21 4 21 6V15Q21 17 19 17H5Q3 17 3 15V6Q3 4 5 4Z M12 17V21 M8 21H16",
    [IC_MEMORY]="M2 6H22V18H2Z M6 10V13 M10 10V13 M14 10V13 M18 10V13 M2 16H22",
    [IC_DOWNLOAD]="M12 3V15 M7 10L12 15L17 10 M3 15V18Q3 20 5 20H19Q21 20 21 18V15",
    [IC_FOLDER]="M3 6Q3 4 5 4H10L12.5 7H19Q21 7 21 9V18Q21 20 19 20H5Q3 20 3 18Z M3 10H21",
    [IC_REFRESH]="M4 9A8.5 8.5 0 0 1 20 9 M20 4V9H15 M20 15A8.5 8.5 0 0 1 4 15 M4 20V15H9",
    [IC_TRASH]="M3 6H21 M9 6V3H15V6 M6 6L7 21H17L18 6 M10 10V17 M14 10V17",
    [IC_RESET]="M4 10A8.5 8.5 0 1 1 5 17 M4 4V10H10",
    [IC_CHIP]="M6 6H18V18H6Z M10 10H14V14H10Z M9 3V6 M15 3V6 M9 18V21 M15 18V21 M3 9H6 M3 15H6 M18 9H21 M18 15H21",
    [IC_SCAN]="M3 8V4H7 M17 4H21V8 M21 16V20H17 M7 20H3V16 M3 12H21",
    [IC_ROTATE]="M18 8C8 3 0 10 3 14C6 19 20 19 21 12 M16 4L19 8L14 10",
    [IC_SIGN_OUT]="M10 4H5Q3 4 3 6V18Q3 20 5 20H10 M9 12H21 M16 7L21 12L16 17",
    [IC_VOLUME]="M3 9H7L12 5V19L7 15H3Z M15 9Q18 12 15 15 M18 6Q24 12 18 18"
};
static SDL_Texture *marks[IC_COUNT];

static void clear_marks(void) {
    for(int i=0;i<IC_COUNT;i++) { SDL_DestroyTexture(marks[i]); marks[i]=NULL; }
}
static SDL_Texture *svg_texture(const char *svg,int size) {
    SDL_IOStream *stream=SDL_IOFromConstMem(svg,SDL_strlen(svg));
    if(!stream) return NULL;
    SDL_Surface *surface=IMG_LoadSizedSVG_IO(stream,size,size);
    SDL_CloseIO(stream);
    if(!surface) return NULL;
    SDL_Texture *t=SDL_CreateTextureFromSurface(canvas,surface);
    SDL_DestroySurface(surface);
    if(t) SDL_SetTextureScaleMode(t,SDL_SCALEMODE_LINEAR);
    return t;
}
static void mark(SettingsIcon icon,float x,float cy,float size,Uint32 c) {
    if(icon>=IC_COUNT || (clipping && (cy+size<top || cy-size>bottom))) return;
    if(!marks[icon]) {
        char svg[768];
        SDL_snprintf(svg,sizeof svg,
            "<svg xmlns='http://www.w3.org/2000/svg' width='24' height='24' viewBox='0 0 24 24'>"
            "<path fill='none' stroke='#ffffff' stroke-width='%s' stroke-linejoin='round' stroke-linecap='round' d='%s'/></svg>",
            icon==IC_WAND || icon==IC_LAYERS?"1.45":"1.8",paths[icon]);
        marks[icon]=svg_texture(svg,48);
    }
    SDL_Texture *t=marks[icon];
    if(!t) return;
    SDL_SetTextureColorMod(t,c>>16,c>>8,c);
    SDL_RenderTexture(canvas,t,NULL,&(SDL_FRect){x,cy-size/2,size,size});
}
