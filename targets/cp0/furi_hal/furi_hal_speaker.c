/* Speaker: the Flipper piezo is a PWM square wave; here an ALSA thread plays the
 * same square wave on the CardputerZero speaker. Without ALSA the calls are
 * accepted and nothing is played. */
#include <furi_hal_speaker.h>
#include <furi.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>

#define TAG "FuriHalSpeaker"

static FuriMutex* speaker_mutex;

#ifdef POCKETRF_HAVE_ALSA
#include <alsa/asoundlib.h>

#define SPK_RATE   22050
#define SPK_PERIOD 256

static struct {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    atomic_bool playing;
    _Atomic float frequency;
    _Atomic float volume;
    bool started;
} spk = {.lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER};

static snd_pcm_t* spk_open(void) {
    snd_pcm_t* pcm = NULL;
    const char* dev = getenv("POCKETRF_AUDIO_DEVICE");
    if(snd_pcm_open(&pcm, dev ? dev : "default", SND_PCM_STREAM_PLAYBACK, 0) < 0) return NULL;
    if(snd_pcm_set_params(
           pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, SPK_RATE, 1, 40000) <
       0) {
        snd_pcm_close(pcm);
        return NULL;
    }
    return pcm;
}

/* Plain pthread, not a FreeRTOS task: it must never call furi/FreeRTOS APIs. */
static void* spk_thread(void* arg) {
    (void)arg;
    snd_pcm_t* pcm = NULL;
    int16_t buf[SPK_PERIOD];
    double phase = 0;
    for(;;) {
        pthread_mutex_lock(&spk.lock);
        while(!atomic_load(&spk.playing)) {
            if(pcm) {
                snd_pcm_drop(pcm);
                snd_pcm_close(pcm);
                pcm = NULL;
            }
            pthread_cond_wait(&spk.cond, &spk.lock);
        }
        pthread_mutex_unlock(&spk.lock);
        if(!pcm) {
            pcm = spk_open();
            if(!pcm) {
                atomic_store(&spk.playing, false);
                continue;
            }
        }
        float f = atomic_load(&spk.frequency);
        float v = atomic_load(&spk.volume);
        int16_t amp = (int16_t)(fminf(fmaxf(v, 0.f), 1.f) * 12000.f);
        for(int i = 0; i < SPK_PERIOD; i++) {
            buf[i] = phase < 0.5 ? amp : -amp;
            phase += f / SPK_RATE;
            if(phase >= 1.0) phase -= floor(phase);
        }
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, buf, SPK_PERIOD);
        if(n < 0) snd_pcm_recover(pcm, (int)n, 1);
    }
    return NULL;
}

static void spk_thread_start(void) {
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    spk.started = pthread_create(&spk.thread, NULL, spk_thread, NULL) == 0;
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    if(spk.started) pthread_detach(spk.thread);
}
#endif

void furi_hal_speaker_init(void) {
    furi_check(speaker_mutex == NULL);
    speaker_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
#ifdef POCKETRF_HAVE_ALSA
    spk_thread_start();
#endif
}

void furi_hal_speaker_deinit(void) {
    furi_check(speaker_mutex != NULL);
    furi_mutex_free(speaker_mutex);
    speaker_mutex = NULL;
}

bool furi_hal_speaker_acquire(uint32_t timeout) {
    furi_check(!FURI_IS_IRQ_MODE());
    return furi_mutex_acquire(speaker_mutex, timeout) == FuriStatusOk;
}

void furi_hal_speaker_release(void) {
    furi_check(!FURI_IS_IRQ_MODE());
    furi_check(furi_hal_speaker_is_mine());
    furi_hal_speaker_stop();
    furi_check(furi_mutex_release(speaker_mutex) == FuriStatusOk);
}

bool furi_hal_speaker_is_mine(void) {
    return FURI_IS_IRQ_MODE() ||
           furi_mutex_get_owner(speaker_mutex) == furi_thread_get_current_id();
}

void furi_hal_speaker_start(float frequency, float volume) {
    furi_check(furi_hal_speaker_is_mine());
    if(volume <= 0 || frequency <= 0) {
        furi_hal_speaker_stop();
        return;
    }
#ifdef POCKETRF_HAVE_ALSA
    atomic_store(&spk.frequency, frequency);
    atomic_store(&spk.volume, volume);
    pthread_mutex_lock(&spk.lock);
    atomic_store(&spk.playing, true);
    pthread_cond_signal(&spk.cond);
    pthread_mutex_unlock(&spk.lock);
#endif
}

void furi_hal_speaker_set_volume(float volume) {
    furi_check(furi_hal_speaker_is_mine());
#ifdef POCKETRF_HAVE_ALSA
    atomic_store(&spk.volume, volume);
#else
    (void)volume;
#endif
}

void furi_hal_speaker_stop(void) {
    furi_check(furi_hal_speaker_is_mine());
#ifdef POCKETRF_HAVE_ALSA
    atomic_store(&spk.playing, false);
#endif
}
