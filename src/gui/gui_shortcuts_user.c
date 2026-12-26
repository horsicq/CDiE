/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "gui_shortcuts_user.h"
#include <xxwidgets/xxwidgets_settings.h>
#include <string.h>

#define KEY_PREFIX "cdie/Shortcuts/"
#define EXTRA_KEYS_MAX 8 /* the table has at most one more key per action */

/* The names in the settings, by gui_shortcut_action: never change one. */
static const char *const ids[GUI_SHORTCUT_COUNT] = {
    NULL,     "Open",    "Exit",   "Scan",      "Recent",  "Report",  "About",   "Options",   "DatabaseFolders", "Fonts",   "UpdateDatabase", "FileInformation",
    "Entropy", "Hash",   "Strings", "HexView",  "Disasm",  "MemoryMap", "Imports", "Exports", "Resources",       "Symbols", "Extractor"};

static xxwidgets_shortcut_command commands[GUI_SHORTCUT_COUNT];
static char standard[GUI_SHORTCUT_COUNT][XXWIDGETS_SHORTCUT_TEXT_MAX];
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
    return 1;
}

/* xxwidgets has no "?" key: the Mac help key Cmd+? is typed as Shift and "/". */
static int parse_key(const char *text, unsigned int *key, unsigned int *modifiers)
{
    char plain[XXWIDGETS_SHORTCUT_TEXT_MAX];
    size_t length = strlen(text);
    int help = length && length < sizeof(plain) && text[length - 1] == '?';
    if (help) {
        memcpy(plain, text, length + 1);
        plain[length - 1] = '/';
        text = plain;
    }
    if (!length || xxwidgets_shortcut_parse(text, key, modifiers) != XXWIDGETS_OK) return 0;
    if (help) *modifiers |= XXWIDGETS_MOD_SHIFT;
    return 1;
}

static int same_key(const char *first, const char *second)
{
    unsigned int key, modifiers, other_key, other_modifiers;
    return parse_key(first, &key, &modifiers) && parse_key(second, &other_key, &other_modifiers) && key == other_key && modifiers == other_modifiers;
}

/* The second standard key of an action, while it works. */
static int extra_key(gui_shortcut_action action, char *key, int *menu)
{
    size_t i;
    if (!gui_shortcuts_user_key(action)[0] || !table_key(action, 1, key, menu)) return 0;
    for (i = 0; i < set.count; ++i)
        if (same_key(set.keys[i], key)) return 0;
    return 1;
}

xxwidgets_status gui_shortcuts_user_start(xx_settings *settings, int with_update, void (*changed)(void *user), void *user)
{
    size_t count = 0;
    int action, menu;
    gui_shortcuts_user_stop();
    for (action = GUI_SHORTCUT_NONE + 1; action < GUI_SHORTCUT_COUNT; ++action) {
        if (action == GUI_SHORTCUT_UPDATE && !with_update) continue;
        if (!table_key((gui_shortcut_action)action, 0, standard[count], &menu)) standard[count][0] = 0;
        commands[count].id = ids[action];
        commands[count].name = gui_shortcuts_name((gui_shortcut_action)action);
        commands[count].sequence = standard[count];
        commands[count].action = action;
        ++count;
    }
    store = settings;
    on_changed = changed;
    on_changed_user = user;
    return xxwidgets_shortcut_set_load(&set, commands, count, settings, KEY_PREFIX);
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
    static char key[XXWIDGETS_SHORTCUT_TEXT_MAX];
    int menu = 0;
    return extra_key(action, key, &menu) && menu ? key : gui_shortcuts_user_key(action);
}

xxwidgets_status gui_shortcuts_user_install(xxwidgets_widget *window, int action_base)
{
    xxwidgets_shortcut bindings[GUI_SHORTCUT_COUNT + EXTRA_KEYS_MAX];
    char extras[EXTRA_KEYS_MAX][XXWIDGETS_SHORTCUT_TEXT_MAX], first[XXWIDGETS_SHORTCUT_TEXT_MAX];
    size_t i, count = 0, extra = 0;
    xxwidgets_status status;
    if (!set.commands) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < set.count; ++i) {
        gui_shortcut_action action = (gui_shortcut_action)set.commands[i].action;
        int menu = 0;
        /* A standard menu-bar key is pressed there, not bound again. */
        if (set.keys[i][0] && !(table_key(action, 0, first, &menu) && menu && same_key(first, set.keys[i]))) {
            bindings[count].sequence = set.keys[i];
            bindings[count++].action = action_base + (int)action;
        }
        if (extra < EXTRA_KEYS_MAX && extra_key(action, extras[extra], &menu) && !menu) {
            bindings[count].sequence = extras[extra++];
            bindings[count++].action = action_base + (int)action;
        }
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
    status = xxwidgets_shortcut_set_edit(&set, owner, store, KEY_PREFIX, &accepted);
    if (accepted && bound_window) bound = gui_shortcuts_user_install(bound_window, bound_base);
    return status != XXWIDGETS_OK ? status : bound;
}
