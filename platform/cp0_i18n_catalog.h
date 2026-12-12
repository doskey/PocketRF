#pragma once
/* Compiled translation catalogs (generated from the i18n .po files by scripts/i18n_gen.py). */
#include <stddef.h>

typedef struct {
    const char* ctx; /* app id, or NULL for every app */
    const char* en;
    const char* tr;
} Cp0I18nEntry;

typedef struct {
    const Cp0I18nEntry* exact; /* sorted by en (strcmp), then ctx */
    size_t exact_count;
    const Cp0I18nEntry* format; /* printf-style entries */
    size_t format_count;
} Cp0I18nCatalog;

extern const Cp0I18nCatalog cp0_i18n_catalog_zh_hans;
extern const Cp0I18nCatalog cp0_i18n_catalog_zh_hant;
extern const Cp0I18nCatalog cp0_i18n_catalog_ja;
extern const Cp0I18nCatalog cp0_i18n_catalog_ko;
extern const Cp0I18nCatalog cp0_i18n_catalog_es;
extern const Cp0I18nCatalog cp0_i18n_catalog_pt;
extern const Cp0I18nCatalog cp0_i18n_catalog_de;
extern const Cp0I18nCatalog cp0_i18n_catalog_ru;
