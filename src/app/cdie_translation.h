/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef CDIE_TRANSLATION_H
#define CDIE_TRANSLATION_H
/* CDiE's names for the shared xxwidgets translation layer (xxwidgets_tr.h),
 * which documents each function. The CDIE_ macros are also the keywords of the
 * cdie_update_translations target.
 *
 * Open before creating controls and close before destroying the app. Without a
 * path the catalog is the one CDIE_TRANSLATION names; unset means English. */
#include <xxwidgets/xxwidgets_tr.h>
#define CDIE_TR(text) XXTR(text)
#define CDIE_FMT(text) XXTRF(text)
#define CDIE_N_(text) XXTR_NOOP(text)

#define cdie_translation_open(app, path, error_line) xxwidgets_tr_open((app), (path), "CDIE_TRANSLATION", (error_line))
#define cdie_translation_close() xxwidgets_tr_bind(NULL)
#define cdie_translation_gettext xxwidgets_tr
#define cdie_translation_format xxwidgets_tr_format
#define cdie_translation_ngettext xxwidgets_tr_plural
#define cdie_translation_snprintf xxwidgets_tr_snprintf
#define cdie_translation_arguments xxwidgets_tr_arguments
#ifdef _WIN32
#define cdie_translation_swprintf xxwidgets_tr_swprintf
#define cdie_translation_swprintf_utf8 xxwidgets_tr_swprintf_utf8
#endif
#endif
