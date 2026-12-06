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
#define SPK_QUEUE 128 /* power of two */

/* Every start/stop/volume change is queued with its time. The thread plays
 * them on the same timeline, so when the codec is slow to open (it is closed
 * while idle) a short melody such as the NFC success sound still plays whole,
 * just a little late, instead of being over before the first sample. */
typedef struct {
    int64_t t_ns;
    float frequency; /* <= 0: silence */
    float volume;
} SpkEvent;

static struct {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    SpkEvent queue[SPK_QUEUE];
    atomic_uint head; /* written by the furi side (holder of speaker_mutex) */
    atomic_uint tail; /* written by the ALSA thread */
    float frequency; /* last values set, furi side only */
    float volume;
    bool started;
} spk = {.lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER};

static int64_t spk_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec;
}

/* Never blocks the caller on the ALSA thread: the lock is only held by the
 * thread around pthread_cond_wait. */
static void spk_push(float frequency, float volume) {
    unsigned head = atomic_load_explicit(&spk.head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&spk.tail, memory_order_acquire);
    if(head - tail >= SPK_QUEUE) return; /* thread stuck: drop */
    spk.queue[head % SPK_QUEUE] =
        (SpkEvent){.t_ns = spk_now_ns(), .frequency = frequency, .volume = volume};
    atomic_store_explicit(&spk.head, head + 1, memory_order_release);
    pthread_mutex_lock(&spk.lock);
    pthread_cond_signal(&spk.cond);
    pthread_mutex_unlock(&spk.lock);
}

static bool spk_queue_empty(void) {
    return atomic_load_explicit(&spk.head, memory_order_acquire) ==
           atomic_load_explicit(&spk.tail, memory_order_relaxed);
}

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

/* Same wave as the Flipper piezo: a pulse whose width is volume^3 / 2 of the
 * period (furi_hal_speaker_calculate_compare on f7), with the DC removed. */
static int16_t spk_sample(double* phase, float f, float v) {
    if(f <= 0 || v <= 0) return 0;
    if(v > 1) v = 1;
    float duty = v * v * v / 2.f;
    int16_t out = (int16_t)(*phase < duty ? SPK_AMPLITUDE * (1.f - duty) : -SPK_AMPLITUDE * duty);
    *phase += f / SPK_RATE;
    if(*phase >= 1.0) *phase -= floor(*phase);
    return out;
}

/* Plain pthread, not a FreeRTOS task: it must never call furi/FreeRTOS APIs. */
static void* spk_thread(void* arg) {
    (void)arg;
    snd_pcm_t* pcm = NULL;
    int16_t buf[SPK_PERIOD];
    double phase = 0;
    float f = 0, v = 0; /* what is sounding now */
    uint64_t pos = 0; /* samples generated since the anchor */
    int64_t anchor_ns = 0; /* event time that maps to sample 0 */
    int64_t last_sound = 0;
    /* One log line per burst, to tell "never asked" from "asked but silent". */
    struct {
        int64_t open_ms;
        unsigned events, xruns;
        uint64_t sound_samples;
        float fmin, fmax, vmax;
    } st = {0};
    for(;;) {
        bool silent = f <= 0 || v <= 0;
        if(silent && spk_queue_empty() && (!pcm || spk_now_ns() - last_sound > SPK_HOLD_NS)) {
            /* Close without the lock: a furi task calling start() must never
             * wait on this thread. */
            if(pcm) {
                snd_pcm_drain(pcm);
                snd_pcm_close(pcm);
                pcm = NULL;
                fprintf(
                    stderr,
                    "[speaker] burst: open %lld ms, %u changes, %llu ms sound, %.0f-%.0f Hz, vol max %.2f, %u xruns\n",
                    (long long)st.open_ms,
                    st.events,
                    (unsigned long long)(st.sound_samples * 1000 / SPK_RATE),
                    st.fmin,
                    st.fmax,
                    st.vmax,
                    st.xruns);
            }
            pthread_mutex_lock(&spk.lock);
            while(spk_queue_empty())
                pthread_cond_wait(&spk.cond, &spk.lock);
            pthread_mutex_unlock(&spk.lock);
        }
        if(!pcm) {
            int64_t t0 = spk_now_ns();
            pcm = spk_open();
            memset(&st, 0, sizeof(st));
            st.open_ms = (spk_now_ns() - t0) / 1000000;
            if(!pcm) {
                /* No speaker: forget what was asked and wait for new notes. */
                atomic_store(&spk.tail, atomic_load(&spk.head));
                f = v = 0;
                sleep(1);
                continue;
            }
        }
        for(int i = 0; i < SPK_PERIOD; i++) {
            for(;;) {
                unsigned tail = atomic_load_explicit(&spk.tail, memory_order_relaxed);
                if(tail == atomic_load_explicit(&spk.head, memory_order_acquire)) break;
                SpkEvent* e = &spk.queue[tail % SPK_QUEUE];
                if(f <= 0 || v <= 0) {
                    /* Starting from silence: this event plays now and sets
                     * the timeline for the ones after it. */
                    anchor_ns = e->t_ns;
                    pos = 0;
                } else if((uint64_t)(e->t_ns - anchor_ns) * SPK_RATE / 1000000000ull > pos) {
                    break; /* not due yet */
                }
                if(e->frequency > 0 && e->volume > 0 && (f <= 0 || v <= 0)) phase = 0;
                f = e->frequency;
                v = e->volume;
                st.events++;
                if(f > 0 && v > 0) {
                    if(st.fmin == 0 || f < st.fmin) st.fmin = f;
                    if(f > st.fmax) st.fmax = f;
                    if(v > st.vmax) st.vmax = v;
                }
                atomic_store_explicit(&spk.tail, tail + 1, memory_order_release);
            }
            buf[i] = spk_sample(&phase, f, v);
            if(f > 0 && v > 0) st.sound_samples++;
            pos++;
        }
        if(f > 0 && v > 0) last_sound = spk_now_ns();
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, buf, SPK_PERIOD);
        if(n < 0) st.xruns++;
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
    spk.frequency = frequency;
    spk.volume = volume;
    spk_push(frequency, volume);
#endif
}

void furi_hal_speaker_set_volume(float volume) {
    furi_check(furi_hal_speaker_is_mine());
#ifdef POCKETRF_HAVE_ALSA
    if(spk.frequency > 0 && spk.volume != volume) {
        spk.volume = volume;
        spk_push(spk.frequency, volume);
    }
#else
    (void)volume;
#endif
}

void furi_hal_speaker_stop(void) {
    furi_check(furi_hal_speaker_is_mine());
#ifdef POCKETRF_HAVE_ALSA
    if(spk.frequency > 0) {
        spk.frequency = 0;
        spk_push(0, 0);
    }
#endif
}
