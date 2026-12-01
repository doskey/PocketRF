/* FilpperApp builds every app into the binary, so loading ARM .fap ELF files is
 * not possible. This keeps the loader's external-app path linkable: any .fap
 * path reports "invalid file" and the loader shows its normal error dialog. */
#include <flipper_application/flipper_application.h>
#include <loader/firmware_api/firmware_api.h>

struct FlipperApplication {
    FlipperApplicationManifest manifest;
};

const ElfApiInterface* const firmware_api_interface = NULL;

const char* flipper_application_preload_status_to_string(FlipperApplicationPreloadStatus status) {
    switch(status) {
    case FlipperApplicationPreloadStatusSuccess:
        return "Success";
    case FlipperApplicationPreloadStatusInvalidFile:
        return ".fap files are not supported, apps are built in";
    case FlipperApplicationPreloadStatusNotEnoughMemory:
        return "Not enough memory";
    case FlipperApplicationPreloadStatusInvalidManifest:
        return "Invalid manifest";
    case FlipperApplicationPreloadStatusApiTooOld:
        return "API too old";
    case FlipperApplicationPreloadStatusApiTooNew:
        return "API too new";
    case FlipperApplicationPreloadStatusTargetMismatch:
        return "Hardware target mismatch";
    }
    return "Unknown error";
}

const char* flipper_application_load_status_to_string(FlipperApplicationLoadStatus status) {
    switch(status) {
    case FlipperApplicationLoadStatusSuccess:
        return "Success";
    case FlipperApplicationLoadStatusUnspecifiedError:
        return "Unknown error";
    case FlipperApplicationLoadStatusMissingImports:
        return "Missing imports";
    }
    return "Unknown error";
}

FlipperApplication*
    flipper_application_alloc(Storage* storage, const ElfApiInterface* api_interface) {
    UNUSED(storage);
    UNUSED(api_interface);
    return malloc(sizeof(FlipperApplication));
}

void flipper_application_free(FlipperApplication* app) {
    free(app);
}

FlipperApplicationPreloadStatus
    flipper_application_preload(FlipperApplication* app, const char* path) {
    UNUSED(app);
    UNUSED(path);
    return FlipperApplicationPreloadStatusTargetMismatch;
}

FlipperApplicationPreloadStatus
    flipper_application_preload_manifest(FlipperApplication* app, const char* path) {
    return flipper_application_preload(app, path);
}

const FlipperApplicationManifest* flipper_application_get_manifest(FlipperApplication* app) {
    return &app->manifest;
}

FlipperApplicationLoadStatus flipper_application_map_to_memory(FlipperApplication* app) {
    UNUSED(app);
    return FlipperApplicationLoadStatusUnspecifiedError;
}

FuriThread* flipper_application_alloc_thread(FlipperApplication* app, const char* args) {
    UNUSED(app);
    UNUSED(args);
    furi_crash("fap threads are not supported");
}

bool flipper_application_is_plugin(FlipperApplication* app) {
    UNUSED(app);
    return false;
}

const FlipperAppPluginDescriptor*
    flipper_application_plugin_get_descriptor(FlipperApplication* app) {
    UNUSED(app);
    return NULL;
}

bool flipper_application_load_name_and_icon(
    FuriString* path,
    Storage* storage,
    uint8_t** icon_ptr,
    FuriString* item_name) {
    UNUSED(path);
    UNUSED(storage);
    UNUSED(icon_ptr);
    UNUSED(item_name);
    return false;
}
