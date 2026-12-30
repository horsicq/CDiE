/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef CDIE_GUI_FILE_SEARCH_H
#define CDIE_GUI_FILE_SEARCH_H
#include <xxwidgets/xxwidgets.h>

/* After polling, ask for literal UTF-8 text and select the first match in
 * the read-only viewer. Cancel returns directly to the owner. */
xxwidgets_status gui_file_search_show(xxwidgets_widget *owner, const char *path);
#endif
