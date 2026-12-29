/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef CDIE_GUI_ZIP_H
#define CDIE_GUI_ZIP_H
#include <xxwidgets/xxwidgets.h>

xxwidgets_status gui_zip_details(xxwidgets_widget *owner, const char *path, const char *caption);
xxwidgets_status gui_zip_files(xxwidgets_widget *owner, const char *path);
xxwidgets_status gui_zip_unpack(xxwidgets_widget *owner, const char *path);
#endif
