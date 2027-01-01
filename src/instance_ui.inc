// Use physical pixel boundaries for both the painted controls and their hit areas.
static float snap(float value) {
    return SDL_roundf(value*pixel_scale)/pixel_scale;
}
static SDL_FRect aligned(SDL_FRect b) {
    float x=snap(b.x),y=snap(b.y);
    return (SDL_FRect){x,y,snap(b.x+b.w)-x,snap(b.y+b.h)-y};
}
enum TextAlign { TEXT_LEFT, TEXT_CENTER, TEXT_TAIL };
static int instance_pixels(int size) {
    return SDL_max(10,(int)SDL_roundf(size*pixel_scale));
}
static float instance_width(const char *s,int size) {
    SDL_Texture *text=raster_text(s,instance_pixels(size),size>=18?2:1);
    return text?text->w/pixel_scale:0;
}
static float instance_text(const char *s,float x,float cy,int size,Uint32 color,float limit,enum TextAlign align) {
    int pixels=instance_pixels(size);
    SDL_Texture *text=raster_text(s,pixels,size>=18?2:1);
    if(!text) return 0;
    float width=SDL_roundf(limit*pixel_scale);
    if(align!=TEXT_TAIL && text->w>width) {
        TTF_SetFontSize(fonts[size>=18?2:1],pixels);
        char clipped[320];
        size_t length=0;
        if(TTF_MeasureString(fonts[size>=18?2:1],s,0,(int)width-pixels,NULL,&length)) {
            SDL_snprintf(clipped,sizeof clipped,"%.*s…",(int)length,s);
            text=raster_text(clipped,pixels,size>=18?2:1);
            if(!text) return 0;
        }
    }
    width=SDL_min(text->w,width);
    float start=x*pixel_scale+(align==TEXT_CENTER?(limit*pixel_scale-width)/2:0);
    SDL_FRect src={align==TEXT_TAIL?text->w-width:0,0,width,text->h};
    SDL_FRect dst={SDL_roundf(start)/pixel_scale,SDL_roundf(cy*pixel_scale-text->h*.5f)/pixel_scale,
                   width/pixel_scale,text->h/pixel_scale};
    SDL_SetTextureColorMod(text,color>>16,color>>8,color);
    SDL_RenderTexture(canvas,text,&src,&dst);
    return dst.w;
}
static void instance_panel(SDL_FRect b,Uint32 border_color,Uint32 fill,bool selected) {
    b=aligned(b);
    float edge=(selected?2.f:1.f)/pixel_scale;
    box(b.x,b.y,b.w,b.h,border_color);
    box(b.x+edge,b.y+edge,b.w-2*edge,b.h-2*edge,fill);
}
