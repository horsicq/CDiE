/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef CDIE_GUI_WINDOW_SIZE_H
#define CDIE_GUI_WINDOW_SIZE_H
/* The main window's size between runs (cdie/WindowSize), kept while Options >
 * Appearance > Remember the window size is on. */
#include <xxwidgets/xxwidgets.h>
#include <xxfclib/settings/xx_settings.h>

/* Replaces the default size by the stored one, never below it. */
void gui_window_size_load(const xx_settings *settings, int *width, int *height);
/* Before the last gui_settings_save of a run. */
void gui_window_size_save(xx_settings *settings, xxwidgets_widget *window);

#endif
