/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef CDIE_GUI_SHORTCUTS_USER_H
#define CDIE_GUI_SHORTCUTS_USER_H
/* The user's keys over the standard table (gui_shortcuts.h), one main window
 * per program. Each standard binding has its own editor row. Alternate
 * keys share the action and use a separate setting with suffix Alternate
 * under cdie/Shortcuts/. */
#include "gui_shortcuts.h"
#include <xxfclib/settings/xx_settings.h>

/* Reads the keys; settings (borrowed until gui_shortcuts_user_stop) may be
 * NULL. changed (optional) runs after every change, for the menu bar. */
xxwidgets_status gui_shortcuts_user_start(xx_settings *settings, int with_update, void (*changed)(void *user), void *user);
void gui_shortcuts_user_stop(void);

/* Main-window bindings carry action_base + action. Hex and Table bindings
 * apply only in the corresponding dialogs subsequently opened by window. */
xxwidgets_status gui_shortcuts_user_install(xxwidgets_widget *window, int action_base);

/* The primary key of an action, "" when unassigned. */
const char *gui_shortcuts_user_key(gui_shortcut_action action);

/* The key a macOS menu item of the action shows: the extra key that belongs to
 * the menu bar while it works, else the key in use. */
const char *gui_shortcuts_user_menu_key(gui_shortcut_action action);

/* The Shortcuts Editor over owner: OK changes, saves and binds the keys. */
xxwidgets_status gui_shortcuts_user_edit(xxwidgets_widget *owner);

#endif
