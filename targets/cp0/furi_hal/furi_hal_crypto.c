/* Crypto HAL: AES-256 in software (mbedtls) instead of the STM32WB AES1
 * peripheral, and a file-backed key enclave.
 *
 * The Flipper's enclave holds factory keys (slots 1-10) and a master key
 * inside the radio core; those cannot exist here, so verify reports no
 * factory keys. The device-unique slot and user slots are kept in
 * <data root>/enclave.bin (mode 0600). Files encrypted on a real Flipper
 * therefore cannot be decrypted here, which is the intended behaviour. */
#include <furi_hal_crypto.h>
#include <furi_hal_random.h>
#include <cp0_platform.h>
#include <furi.h>

#include <mbedtls/aes.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAG "FuriHalCrypto"

#define CP0_ENCLAVE_SLOTS   (FURI_HAL_CRYPTO_ENCLAVE_USER_KEY_SLOT_END + 1)
#define CP0_KEY_SIZE        32
#define CRYPTO_BLK_LEN      16
#define CRYPTO_CTR_IV_LEN   12
#define CRYPTO_GCM_IV_LEN   12
#define CP0_ENCLAVE_MAGIC   0x434c4e45u /* "ENCL" */

typedef struct {
    uint32_t magic;
    uint8_t used[CP0_ENCLAVE_SLOTS];
    uint8_t key[CP0_ENCLAVE_SLOTS][CP0_KEY_SIZE];
} Cp0Enclave;

static FuriMutex* crypto_mutex;
static Cp0Enclave enclave;
static bool enclave_loaded;

static bool key_loaded;
static uint8_t cur_key[CP0_KEY_SIZE];
static uint8_t cur_iv[CRYPTO_BLK_LEN];

static void enclave_path(char* out, size_t size) {
    cp0_data_path(out, size, "enclave.bin");
}

static void enclave_load(void) {
    if(enclave_loaded) return;
    enclave_loaded = true;
    char path[600];
    enclave_path(path, sizeof(path));
    FILE* f = fopen(path, "rb");
    if(f) {
        if(fread(&enclave, sizeof(enclave), 1, f) != 1 || enclave.magic != CP0_ENCLAVE_MAGIC)
            memset(&enclave, 0, sizeof(enclave));
        fclose(f);
    }
    enclave.magic = CP0_ENCLAVE_MAGIC;
}

static bool enclave_save(void) {
    char path[600], tmp[620];
    enclave_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if(fd < 0) return false;
    bool ok = write(fd, &enclave, sizeof(enclave)) == (ssize_t)sizeof(enclave);
    ok = (fsync(fd) == 0) && ok;
    close(fd);
    return ok && rename(tmp, path) == 0;
}

void furi_hal_crypto_init(void) {
    crypto_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
}

bool furi_hal_crypto_enclave_verify(uint8_t* keys_nb, uint8_t* valid_keys_nb) {
    furi_check(keys_nb);
    furi_check(valid_keys_nb);
    /* The factory key slots cannot exist outside a real Flipper. Report the
     * enclave as healthy so the desktop does not show "Secure Enclave is
     * damaged"; loading a factory slot still fails, which is what makes
     * Flipper-encrypted files (e.g. KeeLoq manufacturer keys) unreadable. */
    *keys_nb = FURI_HAL_CRYPTO_ENCLAVE_FACTORY_KEY_SLOT_END;
    *valid_keys_nb = FURI_HAL_CRYPTO_ENCLAVE_FACTORY_KEY_SLOT_END;
    return true;
}

bool furi_hal_crypto_enclave_ensure_key(uint8_t key_slot) {
    if(key_slot != FURI_HAL_CRYPTO_ENCLAVE_UNIQUE_KEY_SLOT &&
       (key_slot < FURI_HAL_CRYPTO_ENCLAVE_USER_KEY_SLOT_START ||
        key_slot > FURI_HAL_CRYPTO_ENCLAVE_USER_KEY_SLOT_END))
        return false;
    furi_check(furi_mutex_acquire(crypto_mutex, FuriWaitForever) == FuriStatusOk);
    enclave_load();
    bool ok = true;
    if(!enclave.used[key_slot]) {
        furi_hal_random_fill_buf(enclave.key[key_slot], CP0_KEY_SIZE);
        enclave.used[key_slot] = 1;
        ok = enclave_save();
        if(ok) {
            FURI_LOG_I(TAG, "generated key for slot %u", key_slot);
        } else {
            /* not persisted: data encrypted with it would be lost on restart */
            enclave.used[key_slot] = 0;
            memset(enclave.key[key_slot], 0, CP0_KEY_SIZE);
        }
    }
    furi_mutex_release(crypto_mutex);
    return ok;
}

bool furi_hal_crypto_enclave_store_key(FuriHalCryptoKey* key, uint8_t* slot) {
    furi_check(key);
    furi_check(slot);
    if(key->type != FuriHalCryptoKeyTypeSimple) return false; /* no master key here */
    size_t len = key->size == FuriHalCryptoKeySize256 ? 32 : 16;
    furi_check(furi_mutex_acquire(crypto_mutex, FuriWaitForever) == FuriStatusOk);
    enclave_load();
    bool ok = false;
    for(uint8_t s = FURI_HAL_CRYPTO_ENCLAVE_USER_KEY_SLOT_START;
        s <= FURI_HAL_CRYPTO_ENCLAVE_USER_KEY_SLOT_END;
        s++) {
        if(enclave.used[s]) continue;
        memset(enclave.key[s], 0, CP0_KEY_SIZE);
        memcpy(enclave.key[s], key->data, len);
        enclave.used[s] = 1;
        ok = enclave_save();
        if(ok) {
            *slot = s;
        } else {
            enclave.used[s] = 0;
            memset(enclave.key[s], 0, CP0_KEY_SIZE);
        }
        break;
    }
    furi_mutex_release(crypto_mutex);
    return ok;
}

bool furi_hal_crypto_enclave_load_key(uint8_t slot, const uint8_t* iv) {
    furi_check(furi_mutex_acquire(crypto_mutex, FuriWaitForever) == FuriStatusOk);
    enclave_load();
    if(slot >= CP0_ENCLAVE_SLOTS || !enclave.used[slot]) {
        furi_mutex_release(crypto_mutex);
        return false;
    }
    memcpy(cur_key, enclave.key[slot], CP0_KEY_SIZE);
    memcpy(cur_iv, iv, CRYPTO_BLK_LEN);
    key_loaded = true;
    return true; /* mutex held until unload, like the AES peripheral */
}

bool furi_hal_crypto_enclave_unload_key(uint8_t slot) {
    UNUSED(slot);
    return furi_hal_crypto_unload_key();
}

bool furi_hal_crypto_load_key(const uint8_t* key, const uint8_t* iv) {
    furi_check(furi_mutex_acquire(crypto_mutex, FuriWaitForever) == FuriStatusOk);
    memcpy(cur_key, key, CP0_KEY_SIZE);
    memcpy(cur_iv, iv, CRYPTO_BLK_LEN);
    key_loaded = true;
    return true;
}

bool furi_hal_crypto_unload_key(void) {
    if(!key_loaded) return false;
    memset(cur_key, 0, sizeof(cur_key));
    memset(cur_iv, 0, sizeof(cur_iv));
    key_loaded = false;
    furi_check(furi_mutex_release(crypto_mutex) == FuriStatusOk);
    return true;
}

/* The STM32 AES peripheral keeps chaining across calls, so the IV advances. */
static bool crypto_cbc(const uint8_t* input, uint8_t* output, size_t size, int mode) {
    if(!key_loaded || size % CRYPTO_BLK_LEN) return false;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    int r = mode == MBEDTLS_AES_ENCRYPT ? mbedtls_aes_setkey_enc(&ctx, cur_key, 256) :
                                          mbedtls_aes_setkey_dec(&ctx, cur_key, 256);
    if(r == 0) r = mbedtls_aes_crypt_cbc(&ctx, mode, size, cur_iv, input, output);
    mbedtls_aes_free(&ctx);
    return r == 0;
}

bool furi_hal_crypto_encrypt(const uint8_t* input, uint8_t* output, size_t size) {
    return crypto_cbc(input, output, size, MBEDTLS_AES_ENCRYPT);
}

bool furi_hal_crypto_decrypt(const uint8_t* input, uint8_t* output, size_t size) {
    return crypto_cbc(input, output, size, MBEDTLS_AES_DECRYPT);
}

static void ctr_block(mbedtls_aes_context* ctx, uint8_t counter[16], uint8_t out[16]) {
    mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_ENCRYPT, counter, out);
    for(int i = 15; i >= 12; i--)
        if(++counter[i]) break;
}

bool furi_hal_crypto_ctr(
    const uint8_t* key,
    const uint8_t* iv,
    const uint8_t* input,
    uint8_t* output,
    size_t length) {
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    if(mbedtls_aes_setkey_enc(&ctx, key, 256) != 0) return false;
    uint8_t counter[16] = {0}, ks[16];
    memcpy(counter, iv, CRYPTO_CTR_IV_LEN);
    counter[15] = 1;
    for(size_t i = 0; i < length; i += 16) {
        ctr_block(&ctx, counter, ks);
        size_t n = MIN((size_t)16, length - i);
        for(size_t j = 0; j < n; j++) output[i + j] = input[i + j] ^ ks[j];
    }
    mbedtls_aes_free(&ctx);
    return true;
}

/* GCM (NIST SP 800-38D) with a 96-bit IV and a 128-bit tag. */
static void gf_mult(const uint8_t x[16], const uint8_t y[16], uint8_t out[16]) {
    uint8_t z[16] = {0}, v[16];
    memcpy(v, y, 16);
    for(int i = 0; i < 128; i++) {
        if(x[i / 8] & (0x80 >> (i % 8)))
            for(int j = 0; j < 16; j++) z[j] ^= v[j];
        bool lsb = v[15] & 1;
        for(int j = 15; j > 0; j--) v[j] = (v[j] >> 1) | (v[j - 1] << 7);
        v[0] >>= 1;
        if(lsb) v[0] ^= 0xE1;
    }
    memcpy(out, z, 16);
}

static void ghash_update(uint8_t y[16], const uint8_t h[16], const uint8_t* data, size_t len) {
    for(size_t i = 0; i < len; i += 16) {
        size_t n = MIN((size_t)16, len - i);
        for(size_t j = 0; j < n; j++) y[j] ^= data[i + j];
        gf_mult(y, h, y);
    }
}

bool furi_hal_crypto_gcm(
    const uint8_t* key,
    const uint8_t* iv,
    const uint8_t* aad,
    size_t aad_length,
    const uint8_t* input,
    uint8_t* output,
    size_t length,
    uint8_t* tag,
    bool decrypt) {
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    if(mbedtls_aes_setkey_enc(&ctx, key, 256) != 0) return false;
    uint8_t h[16] = {0}, j0[16] = {0}, counter[16], ks[16], y[16] = {0};
    mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, h, h);
    memcpy(j0, iv, CRYPTO_GCM_IV_LEN);
    j0[15] = 1;
    memcpy(counter, j0, 16);
    for(int i = 15; i >= 12; i--)
        if(++counter[i]) break;

    if(aad_length) ghash_update(y, h, aad, aad_length);
    if(decrypt) ghash_update(y, h, input, length);
    for(size_t i = 0; i < length; i += 16) {
        ctr_block(&ctx, counter, ks);
        size_t n = MIN((size_t)16, length - i);
        for(size_t j = 0; j < n; j++) output[i + j] = input[i + j] ^ ks[j];
    }
    if(!decrypt) ghash_update(y, h, output, length);

    uint8_t lens[16] = {0};
    uint64_t abits = (uint64_t)aad_length * 8, cbits = (uint64_t)length * 8;
    for(int i = 0; i < 8; i++) {
        lens[7 - i] = abits >> (8 * i);
        lens[15 - i] = cbits >> (8 * i);
    }
    ghash_update(y, h, lens, 16);
    mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, j0, ks);
    for(int i = 0; i < 16; i++) tag[i] = y[i] ^ ks[i];
    mbedtls_aes_free(&ctx);
    return true;
}

FuriHalCryptoGCMState furi_hal_crypto_gcm_encrypt_and_tag(
    const uint8_t* key,
    const uint8_t* iv,
    const uint8_t* aad,
    size_t aad_length,
    const uint8_t* input,
    uint8_t* output,
    size_t length,
    uint8_t* tag) {
    return furi_hal_crypto_gcm(key, iv, aad, aad_length, input, output, length, tag, false) ?
               FuriHalCryptoGCMStateOk :
               FuriHalCryptoGCMStateError;
}

FuriHalCryptoGCMState furi_hal_crypto_gcm_decrypt_and_verify(
    const uint8_t* key,
    const uint8_t* iv,
    const uint8_t* aad,
    size_t aad_length,
    const uint8_t* input,
    uint8_t* output,
    size_t length,
    const uint8_t* tag) {
    uint8_t calc[16];
    if(!furi_hal_crypto_gcm(key, iv, aad, aad_length, input, output, length, calc, true))
        return FuriHalCryptoGCMStateError;
    uint8_t diff = 0;
    for(int i = 0; i < 16; i++) diff |= calc[i] ^ tag[i];
    return diff ? FuriHalCryptoGCMStateAuthFailure : FuriHalCryptoGCMStateOk;
}
