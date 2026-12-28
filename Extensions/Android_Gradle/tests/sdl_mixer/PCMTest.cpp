#include "AudioRuntime.h"
#include "SDLBufferedPCM.h"
#include <SDL.h>
#include <SDL_mixer.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
struct Capture {
    std::atomic<size_t> written{0};
    std::vector<int16_t> samples = std::vector<int16_t>(44100*3);
    static void SDLCALL callback(void* user, Uint8* data, int bytes) {
        auto& self=*static_cast<Capture*>(user);auto source=reinterpret_cast<int16_t*>(data);
        size_t start=self.written.load(std::memory_order_relaxed);
        size_t count=std::min<size_t>(bytes/4,self.samples.size()-std::min(start,self.samples.size()));
        for(size_t i=0;i<count;++i)self.samples[start+i]=source[i*2];
        self.written.store(start+count,std::memory_order_release);
    }
};
void check(bool ok,const char* name){if(!ok)throw std::runtime_error(name);}
void testBuffered(int rate) {
    SDL_InitSubSystem(SDL_INIT_AUDIO);
    check(Mix_OpenAudioDevice(rate, AUDIO_S16SYS, 2, 1024, nullptr, 0) == 0, "device rate");
    auto client = OFEAudio_Acquire();
    check(client != 0, "shared pull device");
    Capture capture;
    Mix_SetPostMix(Capture::callback, &capture);
    {
        unsigned block = 0;
        ofe::audio::SDLBufferedPCM stream(1024, 2, [&](uint8_t* data, size_t frames) {
            // Only the last block carries a signal. Observe it after conversion.
            std::memset(data, ++block == 2 ? 16 : 0, frames * 4);
            return ofe::audio::PCMBuffer::FillResult{frames, 1. / 44100, block == 2};
        });
        auto clock = stream.outputClock();
        for (int pass = 0; pass < 2; ++pass) {
            const auto first = capture.written.load();
            stream.resume(1);
            double previous = clock();
            for (int budget = 200; stream.pending(1); --budget) {
                check(budget > 0, "pull drain timeout");
                SDL_Delay(5);
                const auto current = clock();
                check(current >= previous, "pull clock reversed");
                previous = current;
            }
            const auto last = capture.written.load();
            const auto signal = std::count_if(capture.samples.begin() + first,
                capture.samples.begin() + last, [](int16_t sample) { return sample > 500; });
            check(signal >= 1000, "last PCM block was truncated");
            stream.reset(400);
            check(clock() == .4, "pull reset did not freeze clock");
            block = 0;
        }
    }
    Mix_SetPostMix(nullptr, nullptr);
    OFEAudio_Release(client);
    Mix_CloseAudio();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

int main(){
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    testBuffered(44100);
    testBuffered(48000);
    auto client=OFEAudio_Acquire();check(client!=0,"audio acquisition");
    void* pcm=OFEAudio_CreatePCM();Capture capture;Mix_SetPostMix(Capture::callback,&capture);
    std::vector<int16_t> wave(44100*2);
    for(size_t i=0;i<wave.size()/2;++i)wave[i*2]=wave[i*2+1]=static_cast<int16_t>(8000*std::sin(i*440*6.283185307/44100));
    OFEAudio_PCMWrite(pcm,wave.data(),wave.size()*2,0);OFEAudio_PCMState(pcm,1,1,1);
    SDL_Delay(160);check(OFEAudio_PCMClock(pcm)>80,"device callback clock");
    OFEAudio_PCMState(pcm,0,1,1);double stopped=OFEAudio_PCMClock(pcm);SDL_Delay(50);
    check(OFEAudio_PCMClock(pcm)==stopped,"per-stream pause");
    OFEAudio_PCMReset(pcm,0);OFEAudio_PCMState(pcm,0,1,2);
    OFEAudio_SetSuspended(client,1);capture.written=0;OFEAudio_SetSuspended(client,0);
    OFEAudio_PCMWrite(pcm,wave.data(),wave.size()*2,0);OFEAudio_PCMFlush(pcm);OFEAudio_PCMState(pcm,1,1,2);
    for(int i=0;i<200&&OFEAudio_PCMPending(pcm);++i){OFEAudio_PCMFlush(pcm);SDL_Delay(10);}
    check(OFEAudio_PCMPending(pcm)==0,"tempo tail drain");
    OFEAudio_PCMState(pcm,0,1,2);
    OFEAudio_SetSuspended(client,1);size_t count=capture.written.load();
    int crossings=0;size_t first=count,last=0;
    for(size_t i=1;i<count;++i){if(std::abs(capture.samples[i])>200){first=std::min(first,i);last=i;}if(capture.samples[i-1]<=0&&capture.samples[i]>0)++crossings;}
    check(last>first,"PCM produces non-silent output through Mixer X");
    double seconds=(last-first)/44100.;double frequency=crossings/seconds;
    check(seconds>.35&&seconds<.7,"tempo changes duration");
    check(frequency>410&&frequency<470,"tempo preserves pitch");
    OFEAudio_PCMReset(pcm,1000);check(OFEAudio_PCMPending(pcm)==0&&OFEAudio_PCMClock(pcm)==1000,"seek discards old samples");
    Mix_SetPostMix(nullptr,nullptr);OFEAudio_DestroyPCM(pcm);OFEAudio_Release(client);
    std::cout<<"PASS: actual mixed PCM, pause, reset, bounded queue, tempo duration/pitch and DSP tail ("<<frequency<<" Hz)\n";
}
