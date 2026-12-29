#include "settings.h"

static SDL_AudioStream *stream;
static Uint8 *samples;
static Uint32 length,offset;
static int playing_volume;
static bool unavailable;

// SDL requests only the bytes needed for the next mix. Wrap at the crossfade.
static void SDLCALL feed_forest(void *data,SDL_AudioStream *output,int needed,int total)
{
    (void)data;
    (void)total;
    while(needed>0) {
        Uint32 chunk=SDL_min((Uint32)needed,length-offset);
        if(!SDL_PutAudioStreamData(output,samples+offset,(int)chunk)) return;
        offset+=chunk;
        if(offset==length) offset=0;
        needed-=(int)chunk;
    }
}

void stop_ambience(void)
{
    // Destroy the stream before freeing the samples used by its callback.
    SDL_DestroyAudioStream(stream);
    stream=NULL;
    SDL_free(samples);
    samples=NULL;
    length=offset=0;
    playing_volume=0;
}

void update_ambience(bool focused,int volume)
{
    if(volume<=0) {
        if(stream) stop_ambience();
        unavailable=false;
        return;
    }
    if(!focused) {
        if(playing_volume && !SDL_PauseAudioStreamDevice(stream)) stop_ambience();
        playing_volume=0;
        return;
    }
    if(playing_volume==volume) return;
    if(!stream) {
        if(unavailable) return;
        char path[1200];
        SDL_snprintf(path,sizeof path,"%sassets/forest.wav",SDL_GetBasePath());
        SDL_AudioSpec format;
        bool ready=SDL_WasInit(SDL_INIT_AUDIO) || SDL_InitSubSystem(SDL_INIT_AUDIO);
        if(ready && SDL_LoadWAV(path,&format,&samples,&length) && length)
            stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&format,feed_forest,NULL);
        if(!stream) {
            SDL_Log("Forest ambience unavailable: %s",SDL_GetError());
            stop_ambience();
            unavailable=true;
            return;
        }
    }
    if(!SDL_SetAudioStreamGain(stream,volume/100.f) || (!playing_volume && !SDL_ResumeAudioStreamDevice(stream))) {
        stop_ambience();
        unavailable=true;
        return;
    }
    playing_volume=volume;
}
