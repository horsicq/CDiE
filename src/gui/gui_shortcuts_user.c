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

/* A viewer shortcut belongs to the modal dialog, never the main window.
 * Keep the existing Ctrl and Meta bindings as individually editable rows. */
static const xxwidgets_shortcut_command hex_commands[] = {
    {"HexGoToOffset", CDIE_N_("Hex / Go to / Offset"), "G", XXWIDGETS_VIEWER_HEX_OFFSET},
    {"HexGoToOffsetCtrl", CDIE_N_("Hex / Go to / Offset (alternate 1)"), "Ctrl+G", XXWIDGETS_VIEWER_HEX_OFFSET},
    {"HexGoToOffsetMeta", CDIE_N_("Hex / Go to / Offset (alternate 2)"), "Meta+G", XXWIDGETS_VIEWER_HEX_OFFSET},
    {"HexGoToBeginning", CDIE_N_("Hex / Go to / Beginning"), "", XXWIDGETS_VIEWER_HEX_BEGIN},
    {"HexGoToEnd", CDIE_N_("Hex / Go to / End"), "", XXWIDGETS_VIEWER_HEX_END},
    {"HexGoToSelectionStart", CDIE_N_("Hex / Go to / Selection start"), "", XXWIDGETS_VIEWER_HEX_SELECTION_START},
    {"HexGoToSelectionEnd", CDIE_N_("Hex / Go to / Selection end"), "", XXWIDGETS_VIEWER_HEX_SELECTION_END},
    {"HexDumpToFile", CDIE_N_("Hex / Dump to file"), "Ctrl+D", XXWIDGETS_VIEWER_HEX_DUMP},
    {"HexDumpToFileMeta", CDIE_N_("Hex / Dump to file (alternate)"), "Meta+D", XXWIDGETS_VIEWER_HEX_DUMP},
    {"HexRefresh", CDIE_N_("Hex / Refresh"), "F5", XXWIDGETS_VIEWER_HEX_REFRESH},
    {"HexPrevious", CDIE_N_("Hex / Previous"), "", XXWIDGETS_VIEWER_HEX_PREVIOUS},
    {"HexNext", CDIE_N_("Hex / Next"), "", XXWIDGETS_VIEWER_HEX_NEXT},
    {"HexSelectAll", CDIE_N_("Hex / Select / All"), "Ctrl+A", XXWIDGETS_VIEWER_HEX_SELECT_ALL},
    {"HexSelectAllMeta", CDIE_N_("Hex / Select / All (alternate)"), "Meta+A", XXWIDGETS_VIEWER_HEX_SELECT_ALL},
    {"HexSelectRow", CDIE_N_("Hex / Select / Row"), "", XXWIDGETS_VIEWER_HEX_SELECT_ROW},
    {"HexClearSelection", CDIE_N_("Hex / Select / Clear"), "", XXWIDGETS_VIEWER_HEX_CLEAR},
    {"HexCopy", CDIE_N_("Hex / Copy data"), "Ctrl+C", XXWIDGETS_VIEWER_HEX_COPY},
    {"HexCopyMeta", CDIE_N_("Hex / Copy data (alternate)"), "Meta+C", XXWIDGETS_VIEWER_HEX_COPY},
    {"HexCopyHex", CDIE_N_("Hex / Copy / Hex"), "", XXWIDGETS_VIEWER_HEX_COPY_HEX},
    {"HexCopyText", CDIE_N_("Hex / Copy / Text"), "", XXWIDGETS_VIEWER_HEX_COPY_TEXT},
    {"HexCopyArray", CDIE_N_("Hex / Copy / C array"), "", XXWIDGETS_VIEWER_HEX_COPY_ARRAY},
    {"HexCopyOffset", CDIE_N_("Hex / Copy / Offset"), "", XXWIDGETS_VIEWER_HEX_COPY_OFFSET}};
static const xxwidgets_shortcut_command table_commands[] = {
    {"TableFocus", CDIE_N_("Table / Focus table"), "Ctrl+F", XXWIDGETS_VIEWER_TABLE_FOCUS},
    {"TableFocusMeta", CDIE_N_("Table / Focus table (alternate)"), "Meta+F", XXWIDGETS_VIEWER_TABLE_FOCUS},
    {"TableCopyRow", CDIE_N_("Table / Copy row"), "", XXWIDGETS_VIEWER_TABLE_COPY},
    {"TableCopyVisible", CDIE_N_("Table / Copy visible"), "", XXWIDGETS_VIEWER_TABLE_COPY_VISIBLE}};

#define HEX_COUNT (sizeof(hex_commands) / sizeof(*hex_commands))
#define TABLE_COUNT (sizeof(table_commands) / sizeof(*table_commands))
static xxwidgets_shortcut_set hex_set, table_set;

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
    if (status == XXWIDGETS_OK) status = xxwidgets_shortcut_set_load(&hex_set, hex_commands, HEX_COUNT, settings, KEY_PREFIX);
    if (status == XXWIDGETS_OK) status = xxwidgets_shortcut_set_load(&table_set, table_commands, TABLE_COUNT, settings, KEY_PREFIX);
    if (status != XXWIDGETS_OK) return status;
    /* Escape cannot be assigned by the editor. Also keep it reserved for
     * closing a viewer when the settings file has been edited by hand. */
    for (i = 0; i < hex_set.count; ++i)
        if (same_key(hex_set.keys[i], "Esc")) hex_set.keys[i][0] = 0;
    for (i = 0; i < table_set.count; ++i)
        if (same_key(table_set.keys[i], "Esc")) table_set.keys[i][0] = 0;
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
    memset(&hex_set, 0, sizeof(hex_set));
    memset(&table_set, 0, sizeof(table_set));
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
    xxwidgets_shortcut viewers[HEX_COUNT + TABLE_COUNT];
    for (i = 0; i < hex_set.count; ++i) viewers[i] = (xxwidgets_shortcut){hex_set.keys[i], hex_commands[i].action};
    for (i = 0; i < table_set.count; ++i) viewers[hex_set.count + i] = (xxwidgets_shortcut){table_set.keys[i], table_commands[i].action};
    status = xxwidgets_window_set_viewer_shortcuts(window, viewers, hex_set.count + table_set.count);
    if (status != XXWIDGETS_OK) return status;
    bound_window = window;
    bound_base = action_base;
    if (on_changed) on_changed(on_changed_user);
    return status;
}

static int editor_scope(size_t index)
{
    return index < set.count ? 0 : index < set.count + hex_set.count ? 1 : 2;
}

static int can_share(size_t first, size_t second)
{
    return editor_scope(first) != editor_scope(second);
}

xxwidgets_status gui_shortcuts_user_edit(xxwidgets_widget *owner)
{
    int accepted = 0;
    xxwidgets_status status, bound = XXWIDGETS_OK;
    xxwidgets_shortcut_edit edits[COMMAND_MAX + HEX_COUNT + TABLE_COUNT];
    if (!set.commands) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_shortcut_set_get_edits(&set, edits);
    xxwidgets_shortcut_set_get_edits(&hex_set, edits + set.count);
    xxwidgets_shortcut_set_get_edits(&table_set, edits + set.count + hex_set.count);
    status = xxwidgets_shortcuts_editor_scoped(owner, edits, set.count + hex_set.count + table_set.count, &accepted, can_share);
    if (status != XXWIDGETS_OK || !accepted) return status;
    (void)xxwidgets_shortcut_set_set_edits(&set, edits);
    (void)xxwidgets_shortcut_set_set_edits(&hex_set, edits + set.count);
    (void)xxwidgets_shortcut_set_set_edits(&table_set, edits + set.count + hex_set.count);
    if (store) {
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
        if (status == XXWIDGETS_OK) status = xxwidgets_shortcut_set_save(&hex_set, store, KEY_PREFIX);
        if (status == XXWIDGETS_OK) status = xxwidgets_shortcut_set_save(&table_set, store, KEY_PREFIX);
    }
    if (bound_window) bound = gui_shortcuts_user_install(bound_window, bound_base);
    return status != XXWIDGETS_OK ? status : bound;
}
