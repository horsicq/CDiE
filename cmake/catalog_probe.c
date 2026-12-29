/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include <xxfclib/translation/xx_translation.h>
#include <xxwidgets/xxwidgets_tr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Use the same language table and catalog lookup as Appearance. No display
 * is needed to exercise the PO reader on a build or install directory. */
int main(int argc, char **argv)
{
    size_t i;
    if (argc != 2) return 2;
    for (i = 0; i < xxwidgets_tr_language_count(); ++i) {
        const char *code = xxwidgets_tr_language_at(i)->code;
        xx_translation *catalog = NULL;
        size_t line = 0;
        char *path = xxwidgets_tr_setting_catalog(argv[1], NULL, code, NULL);
        if (!path || xx_translation_load_po_file(path, &catalog, &line) != XX_TRANSLATION_OK ||
            !strcmp(xx_translation_gettext(catalog, "Open file"), "Open file")) {
            fprintf(stderr, "%s.po missing, invalid (line %zu) or untranslated\n", code, line);
            free(path);
            xx_translation_destroy(catalog);
            return 1;
        }
        free(path);
        xx_translation_destroy(catalog);
    }
    printf("Loaded %zu native catalogs\n", i);
    return 0;
}
