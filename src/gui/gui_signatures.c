/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "gui_signatures.h"
#include "gui_error.h"
#include "gui_options.h"
#include "app/cdie_memory_map.h"
#include "app/cdie_paths.h"
#include "app/cdie_translation.h"
#include <xxfclib/die_engine/die_engine_db.h>
#include <xxfclib/formats/xx_data_signature.h>
#include <xxfclib/fs/xx_fs.h>
#include <xxfclib/io/xx_io.h>
#include <xxfclib/list/xx_list.h>
#include <xxfclib/rt/xx_rt.h>
#include <xxwidgets/xxwidgets_forms.h>
#include <xxwidgets/xxwidgets_process.h>
#include <xxwidgets/xxwidgets_strings.h>
#include <stdlib.h>
#include <string.h>

#define GUI_SIGNATURE_RESULTS_MAX 10000U

typedef struct signature_file {
    char *path, *label;
} signature_file;

typedef struct signature_files {
    signature_file *items;
    size_t count, capacity;
} signature_files;

typedef struct signature_entry {
    char *name;
    xx_data_signature signature;
    int endian; /* 0 little, 1 big, -1 either */
} signature_entry;

typedef struct signature_entries {
    signature_entry *items;
    size_t count;
} signature_entries;

typedef struct signature_search {
    xx_io_device *file;
    signature_entries *entries;
    cdie_memory_map_data *map;
    xx_memory_map memory_map;
    xx_data_sig_context context;
    xxwidgets_string_record *rows;
    size_t count, capacity, index;
    int64_t size, next;
    int file_endian, memory_error;
} signature_search;

static int ascii_equal(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned char x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'a' && x <= 'z') x = (unsigned char)(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = (unsigned char)(y - 'a' + 'A');
        if (x != y) return 0;
    }
    return *a == *b;
}

static int has_db_extension(const char *name)
{
    size_t length = strlen(name);
    return length >= 3 && name[length - 3] == '.' && (name[length - 2] == 'd' || name[length - 2] == 'D') &&
           (name[length - 1] == 'b' || name[length - 1] == 'B');
}

static void files_free(signature_files *files)
{
    size_t i;
    for (i = 0; i < files->count; ++i) {
        free(files->items[i].path);
        free(files->items[i].label);
    }
    free(files->items);
    memset(files, 0, sizeof(*files));
}

static int files_add(signature_files *files, const char *path, const char *folder, const char *name)
{
    signature_file *items;
    char *label;
    size_t capacity = files->count == files->capacity ? files->capacity ? files->capacity * 2 : 8 : files->capacity;
    size_t size = strlen(folder) + strlen(name) + 2;
    if (files->count == files->capacity) {
        items = (signature_file *)realloc(files->items, capacity * sizeof(*items));
        if (!items) return 0;
        files->items = items;
        files->capacity = capacity;
    }
    label = (char *)malloc(size);
    if (!label) return 0;
    xx_rt_snprintf(label, size, "%s/%s", folder, name);
    files->items[files->count].path = (char *)malloc(strlen(path) + 1);
    if (!files->items[files->count].path) {
        free(label);
        return 0;
    }
    strcpy(files->items[files->count].path, path);
    files->items[files->count].label = label;
    ++files->count;
    return 1;
}

static int collect_directory(const char *root, const char *folder, signature_files *files)
{
    xx_list_t entries;
    char *directory;
    size_t i;
    int ok = 1;
    if (!xx_list_init(&entries, sizeof(xx_fs_entry_t *), NULL)) return 0;
    directory = xx_fs_path_join(root, folder);
    if (!directory) {
        xx_list_cleanup(&entries);
        return 0;
    }
    if (xx_fs_is_dir(directory) && !xx_fs_list_dir_sorted(directory, &entries, XX_FS_SORT_NAME)) ok = 0;
    for (i = 0; ok && i < xx_list_count(&entries); ++i) {
        xx_fs_entry_t *entry = *(xx_fs_entry_t **)xx_list_at(&entries, i);
        if (entry && entry->type == XX_FS_ENTRY_FILE && has_db_extension(entry->name) && !files_add(files, entry->path, folder, entry->name)) ok = 0;
    }
    for (i = 0; i < xx_list_count(&entries); ++i) xx_fs_entry_free(*(xx_fs_entry_t **)xx_list_at(&entries, i));
    xx_list_cleanup(&entries);
    xx_str_free(directory);
    return ok;
}

/* XBinary's database folder names, from the native memory-map architecture. */
static const char *architecture_folder(const char *architecture)
{
    if (ascii_equal(architecture, "x86") || ascii_equal(architecture, "x86_16") || ascii_equal(architecture, "x86_64")) return "x86";
    if (ascii_equal(architecture, "arm")) return "ARM";
    if (ascii_equal(architecture, "arm64")) return "AArch64";
    if (ascii_equal(architecture, "mips") || ascii_equal(architecture, "mips64")) return "MIPS";
    if (ascii_equal(architecture, "ppc") || ascii_equal(architecture, "ppc64")) return "PowerPC";
    if (ascii_equal(architecture, "sparc") || ascii_equal(architecture, "sparc64")) return "Sparc";
    if (ascii_equal(architecture, "m68k")) return "M68K";
    if (ascii_equal(architecture, "riscv") || ascii_equal(architecture, "riscv64")) return "RISC-V";
    if (ascii_equal(architecture, "wasm")) return "WebAssembly";
    if (ascii_equal(architecture, "s390x")) return "S390X";
    if (ascii_equal(architecture, "xcore")) return "XCORE";
    if (ascii_equal(architecture, "tms320c64x")) return "TMS320C64X";
    if (ascii_equal(architecture, "motorola")) return "Motorola";
    if (ascii_equal(architecture, "mos")) return "MOS";
    if (ascii_equal(architecture, "bpf")) return "BPF";
    return NULL;
}

/* Bundled .db files predate UTF-8. Preserve ASCII and map the remaining bytes
 * through Latin-1, so every display name is valid UTF-8 without touching the
 * ASCII signature notation. */
static char *display_name(const char *text, size_t length)
{
    char *result = (char *)malloc(length * 2 + 1);
    size_t i, used = 0;
    if (!result) return NULL;
    for (i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x80) result[used++] = (char)c;
        else {
            result[used++] = (char)(0xc0 | (c >> 6));
            result[used++] = (char)(0x80 | (c & 0x3f));
        }
    }
    result[used] = 0;
    return result;
}

static void entries_free(signature_entries *entries)
{
    size_t i;
    for (i = 0; i < entries->count; ++i) {
        free(entries->items[i].name);
        xx_data_signature_free(&entries->items[i].signature);
    }
    free(entries->items);
    memset(entries, 0, sizeof(*entries));
}

static int entries_add(signature_entries *entries, signature_entry *entry)
{
    signature_entry *items = (signature_entry *)realloc(entries->items, (entries->count + 1) * sizeof(*items));
    if (!items) return 0;
    entries->items = items;
    entries->items[entries->count++] = *entry;
    memset(entry, 0, sizeof(*entry));
    return 1;
}

static int load_database(const char *path, signature_entries *entries)
{
    int64_t size = 0;
    char *data = xx_fs_read_file(path, &size), *cursor;
    if (!data) return 0;
    cursor = data;
    while (*cursor) {
        char *line = cursor, *end, *first, *second, *name, *info, *pattern;
        signature_entry entry;
        char *normalized;
        memset(&entry, 0, sizeof(entry));
        entry.endian = -1;
        while (*cursor && *cursor != '\n') ++cursor;
        if (*cursor) *cursor++ = 0;
        end = line + strlen(line);
        while (end > line && (unsigned char)end[-1] <= ' ') *--end = 0;
        while ((unsigned char)*line && (unsigned char)*line <= ' ') ++line;
        if (!*line) continue;
        first = strchr(line, ';');
        if (!first) continue;
        *first = 0;
        info = first + 1;
        second = strchr(info, ';');
        if (!second) continue;
        *second = 0;
        pattern = second + 1;
        name = display_name(line, strlen(line));
        normalized = xx_data_sig_normalize(pattern);
        if (!name || !normalized) {
            free(name);
            xx_str_free(normalized);
            xx_str_free(data);
            return 0;
        }
        entry.name = name;
        xx_data_signature_parse(&entry.signature, normalized);
        xx_str_free(normalized);
        if (!entry.signature.count) {
            free(entry.name);
            xx_data_signature_free(&entry.signature);
            continue;
        }
        if (strstr(info, "BE")) entry.endian = 1;
        else if (strstr(info, "LE")) entry.endian = 0;
        if (!entries_add(entries, &entry)) {
            free(entry.name);
            xx_data_signature_free(&entry.signature);
            xx_str_free(data);
            return 0;
        }
    }
    xx_str_free(data);
    return 1;
}

static const xx_memory_record *region_of(const cdie_memory_map_data *map, uint64_t offset)
{
    const xx_memory_record *best = NULL;
    size_t i;
    for (i = 0; map && i < map->count; ++i) {
        const xx_memory_record *record = map->records + i;
        if (record->is_virtual || record->offset < 0 || record->size <= 0 || !record->name[0] || offset < (uint64_t)record->offset ||
            offset - (uint64_t)record->offset >= (uint64_t)record->size)
            continue;
        if (!best || record->size < best->size) best = record;
    }
    return best;
}

static int add_result(signature_search *search, uint64_t offset, uint64_t size, const signature_entry *entry)
{
    xxwidgets_string_record *rows;
    const xx_memory_record *region;
    if (search->count == search->capacity) {
        size_t capacity = search->capacity ? search->capacity * 2 : 32;
        if (capacity > GUI_SIGNATURE_RESULTS_MAX) capacity = GUI_SIGNATURE_RESULTS_MAX;
        rows = (xxwidgets_string_record *)realloc(search->rows, capacity * sizeof(*rows));
        if (!rows) return 0;
        search->rows = rows;
        search->capacity = capacity;
    }
    region = region_of(search->map, offset);
    search->rows[search->count] = (xxwidgets_string_record){offset, size, 0, entry->endian == 1 ? "BE" : entry->endian == 0 ? "LE" : "Any endian", entry->name,
                                                             region ? region->name : NULL, 0, 0};
    if (region && region->address != XX_INVALID_ADDRESS) {
        search->rows[search->count].address = region->address + (offset - (uint64_t)region->offset);
        search->rows[search->count].has_address = 1;
    }
    ++search->count;
    return 1;
}

static xxwidgets_status search_step(void *user, int stop, xx_pd_struct *progress, int *finished)
{
    signature_search *search = (signature_search *)user;
    signature_entry *entry;
    *finished = 0;
    if (stop || xx_pd_is_stopped(progress)) {
        progress->is_stop = true;
        *finished = 1;
        return XXWIDGETS_OK;
    }
    while (search->index < search->entries->count) {
        entry = search->entries->items + search->index;
        if (entry->endian >= 0 && entry->endian != search->file_endian) {
            ++search->index;
            search->next = 0;
            continue;
        }
        break;
    }
    if (search->index >= search->entries->count || search->count >= GUI_SIGNATURE_RESULTS_MAX) {
        *finished = 1;
        return XXWIDGETS_OK;
    }
    while (search->next < search->size && search->count < GUI_SIGNATURE_RESULTS_MAX) {
        int64_t match = xx_io_signature_find(search->file, search->next, search->size - search->next, &entry->signature, &search->context, progress);
        int64_t end = match;
        if (match < 0 || xx_pd_is_stopped(progress)) break;
        if (!xx_io_signature_match(search->file, match, &entry->signature, &search->context, &end) || end <= match) end = match + 1;
        if (!add_result(search, (uint64_t)match, (uint64_t)(end - match), entry)) {
            search->memory_error = 1;
            *finished = 1;
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        search->next = end;
    }
    ++search->index;
    search->next = 0;
    xx_pd_set_current(progress, 0, search->index);
    if (search->index >= search->entries->count || search->count >= GUI_SIGNATURE_RESULTS_MAX) *finished = 1;
    return XXWIDGETS_OK;
}

static void make_context(signature_search *search)
{
    xx_memory_map *map = &search->memory_map;
    int reverse_physical;
    memset(map, 0, sizeof(*map));
    map->binary_size = (int64_t)search->map->file_size;
    map->module_address = search->map->module_address;
    map->entry_point_address = search->map->entry_point_address;
    map->records = search->map->records;
    map->record_count = search->map->count;
    map->endian = search->file_endian ? XX_ENDIAN_BIG : XX_ENDIAN_LITTLE;
    if (!strncmp(search->map->file_type, "PE", 2)) map->file_type = (xx_file_type_t)XFT_PE32;
    else if (ascii_equal(search->map->file_type, "NE")) map->file_type = (xx_file_type_t)XFT_NE;
    else if (ascii_equal(search->map->file_type, "LE")) map->file_type = (xx_file_type_t)XFT_LE;
    else if (ascii_equal(search->map->file_type, "LX")) map->file_type = (xx_file_type_t)XFT_LX;
    else if (ascii_equal(search->map->file_type, "COM")) map->file_type = (xx_file_type_t)XFT_COM;
    else if (ascii_equal(search->map->file_type, "MSDOS")) map->file_type = (xx_file_type_t)XFT_MSDOS;
    else map->file_type = (xx_file_type_t)XFT_BINARY;
    reverse_physical = map->file_type == (xx_file_type_t)XFT_PE32 || map->file_type == (xx_file_type_t)XFT_NE || map->file_type == (xx_file_type_t)XFT_LE ||
                       map->file_type == (xx_file_type_t)XFT_LX;
    xx_data_sig_context_from_memory_map_ex(&search->context, map, reverse_physical ? XX_MEMORY_MAP_LOOKUP_LAST_PHYSICAL : XX_MEMORY_MAP_LOOKUP_FIRST_MATCH, true);
}

xxwidgets_status gui_signatures_show(xxwidgets_widget *owner, const char *path)
{
    gui_options_values preferences;
    signature_files files = {0};
    signature_entries entries = {0};
    signature_search search;
    cdie_memory_map_data *map = NULL;
    xx_pd_struct progress = xx_pd_init();
    xxwidgets_status status = XXWIDGETS_OK;
    char *root = NULL, *error = NULL;
    const char *architecture;
    size_t selection = 0, i;
    int accepted = 0, level = -1;
    if (!owner || !path || !*path) return XXWIDGETS_INVALID_ARGUMENT;
    memset(&search, 0, sizeof(search));
    gui_preferences_get(&preferences);
    root = cdie_expand_data_path(preferences.signatures.path);
    if (!root || !cdie_memory_map_read(path, NULL, &map, &error)) {
        status = gui_error_show_file(owner, CDIE_TR("Signatures"), CDIE_N_("Cannot search the signatures of %s."), path, error);
        goto finish;
    }
    architecture = architecture_folder(map->architecture);
    if (!collect_directory(root, "generic", &files) || (architecture && !collect_directory(root, architecture, &files))) {
        status = XXWIDGETS_OUT_OF_MEMORY;
        goto finish;
    }
    if (!files.count) {
        char text[GUI_PREFERENCE_PATH_MAX + 160];
        cdie_translation_snprintf(text, sizeof(text), CDIE_N_("No signature databases found in %s. Choose the folder in Options > Signatures."), root);
        status = xxwidgets_text_dialog(owner, CDIE_TR("Signatures"), text);
        goto finish;
    }
    search.file_endian = ascii_equal(map->endianness, "BE") ? 1 : ascii_equal(map->endianness, "LE") ? 0 : -1;
    if (search.file_endian < 0) {
        static const char *const choices[] = {CDIE_N_("Little endian"), CDIE_N_("Big endian")};
        const char *translated[] = {CDIE_TR(choices[0]), CDIE_TR(choices[1])};
        status = xxwidgets_choice_dialog(owner, CDIE_TR("Signature endianness"), translated, 2, &selection, &accepted);
        if (status != XXWIDGETS_OK || !accepted) goto finish;
        search.file_endian = (int)selection;
        selection = 0;
        accepted = 0;
    }
    {
        const char **labels = (const char **)malloc(files.count * sizeof(*labels));
        if (!labels) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto finish;
        }
        for (i = 0; i < files.count; ++i) labels[i] = files.items[i].label;
        status = xxwidgets_choice_dialog(owner, CDIE_TR("Signatures"), labels, files.count, &selection, &accepted);
        free(labels);
    }
    if (status != XXWIDGETS_OK || !accepted) goto finish;
    if (!xx_fs_is_file(files.items[selection].path)) {
        status = gui_error_show_file(owner, CDIE_TR("Signatures"), CDIE_N_("Cannot read the signature database %s."), files.items[selection].path, NULL);
        goto finish;
    }
    if (!load_database(files.items[selection].path, &entries)) {
        status = gui_error_show_file(owner, CDIE_TR("Signatures"), CDIE_N_("Cannot read the signature database %s."), files.items[selection].path, NULL);
        goto finish;
    }
    if (!entries.count) {
        status = xxwidgets_text_dialog(owner, CDIE_TR("Signatures"), CDIE_TR("The selected database contains no readable signatures."));
        goto finish;
    }
    search.file = xx_io_file_open(path, "rb");
    if (!search.file || (search.size = xx_io_total_size(search.file)) < 0) {
        status = gui_error_show_file(owner, CDIE_TR("Signatures"), CDIE_N_("Cannot search the signatures of %s."), path, NULL);
        goto finish;
    }
    search.entries = &entries;
    search.map = map;
    make_context(&search);
    level = xx_pd_enter_level(&progress, entries.count, CDIE_TR("Searching signatures"));
    status = xxwidgets_process_dialog(owner, CDIE_TR("Search signatures"), &progress, search_step, &search);
    if (status == XXWIDGETS_OK && !progress.is_stop && !search.memory_error) {
        if (search.count) status = xxwidgets_strings_dialog(owner, CDIE_TR("Signatures"), path, search.size, search.rows, search.count, NULL, NULL);
        else status = xxwidgets_text_dialog(owner, CDIE_TR("Signatures"), CDIE_TR("No matching signatures."));
    }
finish:
    if (level >= 0) xx_pd_leave_level(&progress, level);
    if (search.file) xx_io_close(search.file);
    free(search.rows);
    entries_free(&entries);
    files_free(&files);
    xx_rt_free(map);
    xx_rt_free(error);
    xx_rt_free(root);
    return status;
}
