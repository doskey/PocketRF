/* ELF API tables of the Flipper firmware and its apps. On the Flipper, .fal
 * plugins resolve their imports through these at load time; PocketRF links
 * everything statically, so they only need to exist. */
#include <flipper_application/elf/elf_api_interface.h>
#include <stdint.h>

extern const ElfApiInterface cp0_static_api_interface;

const ElfApiInterface* const application_api_interface = &cp0_static_api_interface; /* JS */
const ElfApiInterface* const nfc_application_api_interface = &cp0_static_api_interface;
const ElfApiInterface* const subghz_application_api_interface = &cp0_static_api_interface;

/* JS modules export their API to other JS modules the same way. */
const ElfApiInterface js_event_loop_hashtable_api_interface = {0};
const ElfApiInterface js_gui_hashtable_api_interface = {0};

/* GNU ELF hash, as lib/flipper_application/api_hashtable. */
uint32_t elf_symbolname_hash(const char* s) {
    uint32_t h = 0x1505;
    for(unsigned char c = *s; c != '\0'; c = *++s) {
        h = (h << 5) + h + c;
    }
    return h;
}
