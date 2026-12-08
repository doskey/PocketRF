#pragma once
/* App pack apps on PocketRF: native shared objects (aarch64 on the C0)
 * installed with the Flipper's names, <appid>.fap for apps and
 * <appid>.fal for their plugins, so the Flipper's Apps browser, loader and
 * PluginManager use them unchanged.
 *
 * Each file carries the Flipper manifest in a ".fapmeta" section and exports
 *   pocketrf_fap_abi    the PocketRF build ABI it was compiled against
 *   pocketrf_fap_entry  (apps)    int32_t (*)(void* args)
 *   pocketrf_fal_entry  (plugins) const FlipperAppPluginDescriptor* (*)(void)
 * It is built by scripts/gen_packs.py + CMake against this firmware's
 * headers and resolves firmware symbols from the pocketrf executable. */
#include <flipper_application/flipper_application.h>
#include <furi.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void* handle;
    FuriThreadCallback app_entry;
    FlipperApplicationPluginEntryPoint plugin_entry;
} Cp0NativeFap;

/** Host file name for a Flipper path (/ext/... -> SD folder). */
bool cp0_native_fap_host_path(const char* path, char* out, size_t out_size);

/** Read and check the manifest without loading the code. */
FlipperApplicationPreloadStatus
    cp0_native_fap_read_manifest(const char* path, FlipperApplicationManifest* manifest);

/** Check the manifest and ABI, load the code and find its entry point. */
FlipperApplicationPreloadStatus cp0_native_fap_load(
    Cp0NativeFap* fap,
    const char* path,
    FlipperApplicationManifest* manifest);

/** Thread stack for an app: the Flipper size, doubled for 64-bit pointers. */
size_t cp0_native_fap_stack_size(const FlipperApplicationManifest* manifest);

/** Link the installed app packs into <sd root>/apps and apps_data. */
void cp0_native_faps_install(const char* sd_root);

/** SD card root on the host, set by the storage service. */
extern char cp0_sd_root[1024];

#ifdef __cplusplus
}
#endif
