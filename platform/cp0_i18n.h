#pragma once
/* PocketRF UI translation.
 *
 * Strings are translated where they are drawn (canvas and GUI elements), not
 * where apps build them, so apps keep their English strings for logic, file
 * names and keys. A catalog (i18n/<lang>.po, compiled into the binary) maps an
 * English string to its translation, optionally only inside one app (msgctxt =
 * app id). Entries with printf conversions ("Freq: %lu MHz") match drawn text
 * with the values filled in and carry them over to the translation. Text with
 * several lines that has no entry of its own is translated line by line. */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    Cp0LangEnglish,
    Cp0LangChineseSimplified,
    Cp0LangChineseTraditional,
    Cp0LangJapanese,
    Cp0LangKorean,
    Cp0LangSpanish,
    Cp0LangPortuguese,
    Cp0LangGerman,
    Cp0LangRussian,
    Cp0LangCount,
} Cp0Lang;

/** Load the saved language ($POCKETRF_LANG overrides it for one run). */
void cp0_i18n_init(void);
Cp0Lang cp0_i18n_get(void);
/** Switch language and save it. */
void cp0_i18n_set(Cp0Lang lang);
/** Name of a language in that language ("English", "简体中文"). */
const char* cp0_i18n_name(Cp0Lang lang);

/** App whose screens are drawn now (set by the loader; NULL: none). */
void cp0_i18n_set_context(const char* appid);

/** Translation of a drawn string, or str itself. A returned string that is
 *  not str or a catalog string stays valid for the next 63 calls. */
const char* cp0_tr(const char* str);
/** Translation as a new malloc'd string, or NULL when str is not translated.
 *  For views that keep the text and lay it out once. */
char* cp0_tr_dup(const char* str);

/** While suppressed (nesting), cp0_tr leaves text as it is: for user content
 *  such as file names and typed text. */
void cp0_i18n_suppress(bool suppress);

/** Layout check ($POCKETRF_I18N_MISSES set): true when draws are logged. */
bool cp0_i18n_debug(void);
/** Log text drawn past the screen edge (x and width in frame pixels). */
void cp0_i18n_note_draw(const char* str, int x, int width, int screen_width);

#ifdef __cplusplus
}
#endif
