/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "gui_window_size.h"
#include "gui_options.h"
#include "gui_preferences.h"
#include <xxwidgets/xxwidgets_settings.h>

#define KEY_WINDOW_SIZE "cdie/WindowSize"

static int remembers(void)
{
    static gui_options_values values; /* large */
    gui_preferences_get(&values);
    return values.appearance.remember_size;
}

void gui_window_size_load(const xx_settings *settings, int *width, int *height)
{
    int stored_width = 0, stored_height = 0;
    if (!settings || !remembers() || !xxwidgets_settings_get_size(settings, KEY_WINDOW_SIZE, &stored_width, &stored_height)) return;
    if (stored_width > *width) *width = stored_width;
    if (stored_height > *height) *height = stored_height;
}

void gui_window_size_save(xx_settings *settings, xxwidgets_widget *window)
{
    xxwidgets_rect size;
    if (!settings || !window || !remembers() || xxwidgets_widget_get_rect(window, &size) != XXWIDGETS_OK || size.width <= 0 || size.height <= 0) return;
    (void)xxwidgets_settings_set_size(settings, KEY_WINDOW_SIZE, size.width, size.height);
}
