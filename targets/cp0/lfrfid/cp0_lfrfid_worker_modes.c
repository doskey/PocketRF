/* LFRFID worker modes for CardputerZero: replaces upstream
 * lib/lfrfid/lfrfid_worker_modes.c.
 *
 * C0 has no 125 kHz coil, so instead of timers and a comparator the modes
 * drive an external reader (cp0_lf.h): reading and emulating go by the
 * reader's protocol support, writing renders the key into T5577 blocks with
 * the Flipper protocol encoders and has the reader write them one by one.
 * RAW read/emulate and setting a T5577 password need the coil itself; the app
 * hides them (patches/0018), and these modes end at once if asked anyway. */
#include <furi.h>
#include <furi_hal.h>
#include <lfrfid/lfrfid_worker_i.h>
#include <lfrfid/tools/t5577.h>
#include <cp0_lf.h>

#include <string.h>

#define TAG "LfRfidWorker"

#define READ_SLICE_MS          1000
#define WRITE_VERIFY_TIME_MS   3000
#define WRITE_DROP_TIME_MS     300
#define WRITE_TOO_LONG_TIME_MS 10000
#define WRITE_MAX_UNSUCCESSFUL 5

void lfrfid_worker_delay(LFRFIDWorker* worker, uint32_t milliseconds) {
    for(uint32_t i = 0; i < milliseconds / 50; i++) {
        if(lfrfid_worker_check_for_stop(worker)) break;
        furi_delay_ms(50);
    }
}

void t5577_trace(LFRFIDT5577 t5577, const char* message) {
    UNUSED(t5577);
    UNUSED(message);
}

static bool worker_stop_check(void* context) {
    return lfrfid_worker_check_for_stop(context);
}

/* Reader result -> protocol dictionary. PROTOCOL_NO when the protocol is unknown here. */
static ProtocolId worker_take_tag(LFRFIDWorker* worker, const Cp0LfTag* tag) {
    ProtocolId id = protocol_dict_get_protocol_by_name(worker->protocols, tag->protocol);
    if(id == PROTOCOL_NO) return PROTOCOL_NO;
    size_t size = protocol_dict_get_data_size(worker->protocols, id);
    if(size != tag->size) {
        FURI_LOG_E(TAG, "%s: %zu bytes from the reader, %zu expected", tag->protocol, tag->size, size);
        return PROTOCOL_NO;
    }
    protocol_dict_set_data(worker->protocols, id, tag->data, size);
    return id;
}

/* ---- read ---- */

static void lfrfid_worker_mode_read_process(LFRFIDWorker* worker) {
    if(worker->read_type == LFRFIDWorkerReadTypePSKOnly ||
       worker->read_type == LFRFIDWorkerReadTypeASK134) {
        /* no PSK / 134.2 kHz decoding in the readers: nothing to wait for */
        while(!lfrfid_worker_check_for_stop(worker)) furi_delay_ms(100);
        return;
    }
    const Cp0LfReadSet set = worker->read_type == LFRFIDWorkerReadTypeASKOnly ? Cp0LfReadAsk :
                                                                                Cp0LfReadAll;
    if(worker->read_cb) worker->read_cb(LFRFIDWorkerReadStartASK, PROTOCOL_NO, worker->cb_ctx);

    while(!lfrfid_worker_check_for_stop(worker)) {
        Cp0LfTag tag;
        Cp0LfResult r = cp0_lf_read(set, &tag, READ_SLICE_MS, worker_stop_check, worker);
        if(r == Cp0LfStopped) break;
        if(r == Cp0LfError) {
            /* unplugged or refused: look again, slowly */
            lfrfid_worker_delay(worker, 500);
            cp0_lf_detect();
            continue;
        }
        if(r != Cp0LfOk) continue;
        ProtocolId id = worker_take_tag(worker, &tag);
        if(id == PROTOCOL_NO) continue;
        FURI_LOG_I(TAG, "read %s", tag.protocol);
        if(worker->read_cb) worker->read_cb(LFRFIDWorkerReadDone, id, worker->cb_ctx);
        break;
    }
}

/* ---- emulate ---- */

static void lfrfid_worker_mode_emulate_process(LFRFIDWorker* worker) {
    Cp0LfTag tag = {0};
    const char* name = protocol_dict_get_name(worker->protocols, worker->protocol);
    strncpy(tag.protocol, name, sizeof(tag.protocol) - 1);
    tag.size = protocol_dict_get_data_size(worker->protocols, worker->protocol);
    if(tag.size > sizeof(tag.data)) tag.size = sizeof(tag.data);
    protocol_dict_get_data(worker->protocols, worker->protocol, tag.data, tag.size);

    bool started = cp0_lf_emulate_start(&tag);
    if(!started) FURI_LOG_W(TAG, "the reader cannot emulate %s", name);
    while(!lfrfid_worker_check_for_stop(worker)) furi_delay_ms(100);
    if(started) cp0_lf_emulate_stop();
}

/* ---- write (T5577 through the reader) ---- */

typedef enum {
    VerifyMatch,
    VerifyNoMatch,
    VerifyUnchecked, /* the reader cannot read this protocol back */
    VerifyAbort,
} VerifyResult;

static VerifyResult write_verify(LFRFIDWorker* worker, const uint8_t* want, size_t size) {
    const char* name = protocol_dict_get_name(worker->protocols, worker->protocol);
    if(!cp0_lf_can_read_protocol(name)) return VerifyUnchecked;
    Cp0LfTag tag;
    Cp0LfResult r = cp0_lf_read(Cp0LfReadAll, &tag, WRITE_VERIFY_TIME_MS, worker_stop_check, worker);
    if(r == Cp0LfStopped) return VerifyAbort;
    if(r == Cp0LfOk && strcmp(tag.protocol, name) == 0 && tag.size == size &&
       memcmp(tag.data, want, size) == 0) {
        return VerifyMatch;
    }
    if(r == Cp0LfOk) FURI_LOG_D(TAG, "verify: read %s, not the written key", tag.protocol);
    return VerifyNoMatch;
}

static void write_callback(LFRFIDWorker* worker, LFRFIDWorkerWriteResult result) {
    if(worker->write_cb) worker->write_cb(result, worker->cb_ctx);
}

static void lfrfid_worker_mode_write_process(LFRFIDWorker* worker) {
    const LFRFIDProtocol protocol = worker->protocol;
    worker->write_chip_name[0] = '\0';

    if(!(cp0_lf_caps() & Cp0LfCanWriteT5577)) {
        write_callback(worker, LFRFIDWorkerWriteProtocolCannotBeWritten);
        return;
    }
    const LFRFIDWriteTargetMask t5577 = LFRFID_WRITE_TARGET_BIT(LFRFIDWriteTargetT5577);
    if(!(lfrfid_write_targets_supported(worker->protocols, protocol) & t5577)) {
        write_callback(worker, LFRFIDWorkerWriteProtocolCannotBeWritten);
        return;
    }
    if(!(worker->write_target_mask & t5577)) {
        /* the reader writes T5577 only */
        write_callback(worker, LFRFIDWorkerWriteNoEnabledTarget);
        return;
    }

    size_t size = protocol_dict_get_data_size(worker->protocols, protocol);
    uint8_t* want = malloc(size);
    protocol_dict_get_data(worker->protocols, protocol, want, size);
    LFRFIDWriteRequest* request = malloc(sizeof(LFRFIDWriteRequest));

    uint32_t start = furi_get_tick();
    bool too_long = false;
    size_t unsuccessful = 0;

    while(!lfrfid_worker_check_for_stop(worker)) {
        memset(request, 0, sizeof(*request));
        request->write_type = LFRFIDWriteTypeT5577;
        /* a verify read leaves its own data in the dictionary */
        protocol_dict_set_data(worker->protocols, protocol, want, size);
        if(!protocol_dict_get_write_data(worker->protocols, protocol, request)) {
            write_callback(worker, LFRFIDWorkerWriteProtocolCannotBeWritten);
            break;
        }
        snprintf(worker->write_chip_name, sizeof(worker->write_chip_name), "T5577");
        write_callback(worker, LFRFIDWorkerWriteStartTarget);

        bool written = true;
        uint32_t blocks = request->t5577.blocks_to_write;
        if(blocks > LFRFID_T5577_BLOCKS_IN_PAGE_0) blocks = LFRFID_T5577_BLOCKS_IN_PAGE_0;
        for(uint32_t b = 0; b < blocks && written; b++) {
            written = cp0_lf_t5577_write_block((uint8_t)b, request->t5577.block[b]);
        }

        if(written) {
            VerifyResult v = write_verify(worker, want, size);
            if(v == VerifyAbort) break;
            if(v == VerifyMatch || v == VerifyUnchecked) {
                if(v == VerifyUnchecked) FURI_LOG_I(TAG, "written; the reader cannot read it back");
                protocol_dict_set_data(worker->protocols, protocol, want, size);
                write_callback(worker, LFRFIDWorkerWriteOK);
                break;
            }
            if(++unsuccessful == WRITE_MAX_UNSUCCESSFUL) {
                write_callback(worker, LFRFIDWorkerWriteFobCannotBeWritten);
            }
        } else if(cp0_lf_reader() == Cp0LfReaderNone) {
            cp0_lf_detect();
        }

        if(!too_long && furi_get_tick() - start > WRITE_TOO_LONG_TIME_MS) {
            too_long = true;
            write_callback(worker, LFRFIDWorkerWriteTooLongToWrite);
        }
        lfrfid_worker_delay(worker, WRITE_DROP_TIME_MS);
    }

    protocol_dict_set_data(worker->protocols, protocol, want, size);
    free(request);
    free(want);
}

/* ---- modes the readers cannot do ---- */

static void lfrfid_worker_mode_write_and_set_pass_process(LFRFIDWorker* worker) {
    /* needs T5577 block reads, which the readers do not offer */
    write_callback(worker, LFRFIDWorkerWriteCannotRead);
}

static void lfrfid_worker_mode_raw_process(LFRFIDWorker* worker) {
    while(!lfrfid_worker_check_for_stop(worker)) furi_delay_ms(100);
}

const LFRFIDWorkerModeType lfrfid_worker_modes[] = {
    [LFRFIDWorkerIdle] = {.process = NULL},
    [LFRFIDWorkerRead] = {.process = lfrfid_worker_mode_read_process},
    [LFRFIDWorkerWrite] = {.process = lfrfid_worker_mode_write_process},
    [LFRFIDWorkerWriteAndSetPass] = {.process = lfrfid_worker_mode_write_and_set_pass_process},
    [LFRFIDWorkerEmulate] = {.process = lfrfid_worker_mode_emulate_process},
    [LFRFIDWorkerReadRaw] = {.process = lfrfid_worker_mode_raw_process},
    [LFRFIDWorkerEmulateRaw] = {.process = lfrfid_worker_mode_raw_process},
};
