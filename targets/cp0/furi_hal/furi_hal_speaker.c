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
#include <string.h>
#include <time.h>

#define SPK_RATE   48000
#define SPK_PERIOD 256 /* 5.3 ms per write */
#define SPK_LATENCY_US 30000
/* Keep the codec open this long after the last note, so short notes of a
 * melody are not cut by the codec and amplifier powering up again. */
#define SPK_HOLD_NS (3ll * 1000000000ll)
#define SPK_AMPLITUDE 30000.f

static struct {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    atomic_bool playing;
    _Atomic float frequency;
    _Atomic float volume;
    bool started;
} spk = {.lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER};

/* The ALSA "default" device of root on the CardputerZero is the HDMI card,
 * which cannot be opened without a display (-524). Pick the board codec
 * (ES8389) instead: the first card that is not HDMI. */
static void spk_pick_device(char* dev, size_t size) {
    const char* env = getenv("POCKETRF_AUDIO_DEVICE");
    if(env && *env) {
        snprintf(dev, size, "%s", env);
        return;
    }
    snprintf(dev, size, "default");
    int card = -1;
    while(snd_card_next(&card) == 0 && card >= 0) {
        char* id = NULL;
        char* name = NULL;
        bool hdmi = false;
        if(snd_card_get_name(card, &name) == 0 && name) {
            hdmi = strcasestr(name, "hdmi") != NULL;
            free(name);
        }
        char ctl[16];
        snd_ctl_t* h;
        snprintf(ctl, sizeof(ctl), "hw:%d", card);
        if(snd_ctl_open(&h, ctl, 0) == 0) {
            snd_ctl_card_info_t* info;
            snd_ctl_card_info_alloca(&info);
            if(snd_ctl_card_info(h, info) == 0) {
                const char* drv = snd_ctl_card_info_get_driver(info);
                if(drv && strcasestr(drv, "hdmi")) hdmi = true;
                id = strdup(snd_ctl_card_info_get_id(info));
            }
            snd_ctl_close(h);
        }
        if(!hdmi && id) {
            snprintf(dev, size, "plughw:CARD=%s,DEV=0", id);
            free(id);
            return;
        }
        free(id);
    }
}

static snd_pcm_t* spk_open(void) {
    static char dev[64];
    if(!dev[0]) spk_pick_device(dev, sizeof(dev));
    snd_pcm_t* pcm = NULL;
    int err = snd_pcm_open(&pcm, dev, SND_PCM_STREAM_PLAYBACK, 0);
    static bool logged;
    if(err < 0) {
        if(!logged) fprintf(stderr, "[speaker] open %s: %s\n", dev, snd_strerror(err));
        logged = true;
        return NULL;
    }
    err = snd_pcm_set_params(
        pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, SPK_RATE, 1, SPK_LATENCY_US);
    if(err < 0) {
        if(!logged) fprintf(stderr, "[speaker] set_params %s: %s\n", dev, snd_strerror(err));
        logged = true;
        snd_pcm_close(pcm);
        return NULL;
    }
    if(!logged) fprintf(stderr, "[speaker] playing on %s\n", dev);
    logged = true;
    return pcm;
}

static int64_t spk_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec;
}

/* Same wave as the Flipper piezo: a pulse whose width is volume^3 / 2 of the
 * period (furi_hal_speaker_calculate_compare on f7), with the DC removed. */
static void spk_fill(int16_t* buf, double* phase, float f, float v) {
    if(f <= 0 || v <= 0) {
        memset(buf, 0, SPK_PERIOD * sizeof(*buf));
        return;
    }
    if(v > 1) v = 1;
    float duty = v * v * v / 2.f;
    float hi = SPK_AMPLITUDE * (1.f - duty);
    float lo = -SPK_AMPLITUDE * duty;
    double step = f / SPK_RATE;
    for(int i = 0; i < SPK_PERIOD; i++) {
        buf[i] = (int16_t)(*phase < duty ? hi : lo);
        *phase += step;
        if(*phase >= 1.0) *phase -= floor(*phase);
    }
}

/* Plain pthread, not a FreeRTOS task: it must never call furi/FreeRTOS APIs. */
static void* spk_thread(void* arg) {
    (void)arg;
    snd_pcm_t* pcm = NULL;
    int16_t buf[SPK_PERIOD];
    double phase = 0;
    int64_t last_note = 0;
    for(;;) {
        bool playing = atomic_load(&spk.playing);
        if(!playing && (!pcm || spk_now_ns() - last_note > SPK_HOLD_NS)) {
            /* Close without the lock: a furi task calling start() must never
             * wait on this thread. */
            if(pcm) {
                snd_pcm_drain(pcm);
                snd_pcm_close(pcm);
                pcm = NULL;
            }
            pthread_mutex_lock(&spk.lock);
            while(!atomic_load(&spk.playing))
                pthread_cond_wait(&spk.cond, &spk.lock);
            pthread_mutex_unlock(&spk.lock);
            playing = true;
        }
        if(!pcm) {
            pcm = spk_open();
            if(!pcm) {
                atomic_store(&spk.playing, false);
                sleep(1);
                continue;
            }
            phase = 0;
        }
        if(playing) {
            last_note = spk_now_ns();
            spk_fill(buf, &phase, atomic_load(&spk.frequency), atomic_load(&spk.volume));
        } else {
            spk_fill(buf, &phase, 0, 0);
            phase = 0;
        }
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, buf, SPK_PERIOD);
        if(n < 0 && snd_pcm_recover(pcm, (int)n, 1) < 0) {
            snd_pcm_close(pcm);
            pcm = NULL;
        }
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
