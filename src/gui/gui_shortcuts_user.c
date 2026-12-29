/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "gui_shortcuts_user.h"
#include "app/cdie_translation.h"
#include <xxwidgets/xxwidgets_settings.h>
#include <stdio.h>
#include <string.h>

#define KEY_PREFIX "cdie/Shortcuts/"
#define COMMAND_MAX (2 * GUI_SHORTCUT_COUNT) /* primary and alternate */

/* The names in the settings, by gui_shortcut_action: never change one. */
static const char *const ids[GUI_SHORTCUT_COUNT] = {
    NULL,     "Open",    "Exit",   "Scan",      "Recent",  "Report",  "About",   "Options",   "DatabaseFolders", "Fonts",   "UpdateDatabase", "FileInformation",
    "Entropy", "Hash",   "Strings", "HexView",  "Disasm",  "MemoryMap", "Imports", "Exports", "Resources",       "Symbols", "Extractor", "FullScreen"};

/* Alternate rows use separate settings but deliver the same action. */
static const struct {
    gui_shortcut_action action;
    const char *id, *name;
} alternates[] = {
    {GUI_SHORTCUT_EXIT, "ExitAlternate", CDIE_N_("Exit (alternate)")},
    {GUI_SHORTCUT_ABOUT, "AboutAlternate", CDIE_N_("About (alternate)")},
    {GUI_SHORTCUT_OPTIONS, "OptionsAlternate", CDIE_N_("Options (alternate)")},
    {GUI_SHORTCUT_DATABASE_PATHS, "DatabaseFoldersAlternate", CDIE_N_("Database folders (alternate)")}};

static xxwidgets_shortcut_command commands[COMMAND_MAX];
static char standard[COMMAND_MAX][XXWIDGETS_SHORTCUT_TEXT_MAX];
static int menu_key[COMMAND_MAX];
static xxwidgets_shortcut_set set;
static xx_settings *store;
static xxwidgets_widget *bound_window;
static int bound_base;
static void (*on_changed)(void *user);
static void *on_changed_user;

/* Copies the key number index of an action; 0 when it has no such key. */
static int table_key(gui_shortcut_action action, size_t index, char *key, int *menu)
{
    const char *text = gui_shortcuts_keys(action, gui_shortcuts_platform());
    size_t length;
    while (index-- && *text) {
        text += strcspn(text, ";");
        if (*text) ++text;
    }
    *menu = *text == '@';
    if (*menu) ++text;
    length = strcspn(text, ";");
    if (!length || length >= XXWIDGETS_SHORTCUT_TEXT_MAX) return 0;
    memcpy(key, text, length);
    key[length] = 0;
    /* The editor knows the Mac help key Cmd+? as Shift+Cmd+/, just
     * like a captured keystroke. Cocoa uses the original spelling. */
    if (!strcmp(key, "Cmd+?")) strcpy(key, "Shift+Cmd+/");
    return 1;
}

static int same_key(const char *first, const char *second)
{
    unsigned int key, modifiers, other_key, other_modifiers;
    return xxwidgets_shortcut_parse(first, &key, &modifiers) == XXWIDGETS_OK &&
           xxwidgets_shortcut_parse(second, &other_key, &other_modifiers) == XXWIDGETS_OK && key == other_key && modifiers == other_modifiers;
}

static int alternate_without_primary(size_t i)
{
    return i && commands[i].action == commands[i - 1].action && !set.keys[i - 1][0];
}

xxwidgets_status gui_shortcuts_user_start(xx_settings *settings, int with_update, void (*changed)(void *user), void *user)
{
    size_t i, count = 0;
    int action;
    xxwidgets_status status;
    gui_shortcuts_user_stop();
    for (action = GUI_SHORTCUT_NONE + 1; action < GUI_SHORTCUT_COUNT; ++action) {
        gui_shortcut_action current = (gui_shortcut_action)action;
        if (!gui_shortcuts_available(current, gui_shortcuts_platform(), with_update)) continue;
        if (!table_key(current, 0, standard[count], &menu_key[count])) standard[count][0] = 0;
        commands[count].id = ids[action];
        commands[count].name = gui_shortcuts_name(current);
        commands[count].sequence = standard[count];
        commands[count].action = action;
        ++count;
        if (!table_key(current, 1, standard[count], &menu_key[count])) continue;
        for (i = 0; i < sizeof(alternates) / sizeof(alternates[0]); ++i)
            if (alternates[i].action == current) break;
        if (i == sizeof(alternates) / sizeof(alternates[0])) return XXWIDGETS_INVALID_ARGUMENT;
        commands[count].id = alternates[i].id;
        commands[count].name = alternates[i].name;
        commands[count].sequence = standard[count];
        commands[count].action = action;
        ++count;
    }
    status = xxwidgets_shortcut_set_load(&set, commands, count, settings, KEY_PREFIX);
    if (status != XXWIDGETS_OK) return status;
    /* Older profiles disabled both keys by clearing the primary. Keep that
     * behavior until the user explicitly assigns an alternate. */
    for (i = 1; settings && i < count; ++i) {
        char name[96], key[64];
        if (!alternate_without_primary(i) || !set.keys[i][0]) continue;
        snprintf(name, sizeof(name), KEY_PREFIX "%s", commands[i].id);
        if (!xxwidgets_settings_get_text(settings, name, key, sizeof(key)) || !same_key(key, set.keys[i])) set.keys[i][0] = 0;
    }
    store = settings;
    on_changed = changed;
    on_changed_user = user;
    return XXWIDGETS_OK;
}

void gui_shortcuts_user_stop(void)
{
    memset(&set, 0, sizeof(set));
    store = NULL;
    bound_window = NULL;
    on_changed = NULL;
}

const char *gui_shortcuts_user_key(gui_shortcut_action action)
{
    return set.commands ? xxwidgets_shortcut_set_key(&set, action) : "";
}

const char *gui_shortcuts_user_menu_key(gui_shortcut_action action)
{
    size_t i;
    for (i = 0; i < set.count; ++i) {
        if (commands[i].action != (int)action || !menu_key[i] || !set.keys[i][0]) continue;
        if (same_key(set.keys[i], "Shift+Cmd+/")) return "Cmd+?";
        return set.keys[i];
    }
    return gui_shortcuts_user_key(action);
}

xxwidgets_status gui_shortcuts_user_install(xxwidgets_widget *window, int action_base)
{
    xxwidgets_shortcut bindings[COMMAND_MAX];
    size_t i, count = 0;
    xxwidgets_status status;
    if (!set.commands) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < set.count; ++i) {
        /* Cocoa handles standard menu keys itself. */
        if (!set.keys[i][0] || (menu_key[i] && same_key(standard[i], set.keys[i]))) continue;
        bindings[count].sequence = set.keys[i];
        bindings[count++].action = action_base + commands[i].action;
    }
    status = xxwidgets_window_set_shortcuts(window, bindings, count);
    if (status != XXWIDGETS_OK) return status;
    bound_window = window;
    bound_base = action_base;
    if (on_changed) on_changed(on_changed_user);
    return status;
}

xxwidgets_status gui_shortcuts_user_edit(xxwidgets_widget *owner)
{
    int accepted = 0;
    xxwidgets_status status, bound = XXWIDGETS_OK;
    if (!set.commands) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_shortcut_set_edit(&set, owner, NULL, KEY_PREFIX, &accepted);
    if (status == XXWIDGETS_OK && accepted && store) {
        /* A missing alternate means disabled when the primary is empty.
         * Save even the standard alternate explicitly in that case, while
         * keeping the real defaults available to the editor's Reset. */
        xxwidgets_shortcut_command defaults[COMMAND_MAX];
        xxwidgets_shortcut_set saved = set;
        size_t i;
        memcpy(defaults, commands, set.count * sizeof(*defaults));
        for (i = 1; i < set.count; ++i)
            if (alternate_without_primary(i)) defaults[i].sequence = "";
        saved.commands = defaults;
        status = xxwidgets_shortcut_set_save(&saved, store, KEY_PREFIX);
    }
    if (accepted && bound_window) bound = gui_shortcuts_user_install(bound_window, bound_base);
    return status != XXWIDGETS_OK ? status : bound;
}
