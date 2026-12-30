/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "gui_file_search.h"
#include "gui_error.h"
#include "gui_hex_view.h"
#include <xxfclib/data/xx_data.h>
#include <xxfclib/data/xx_pd.h>
#include <xxwidgets/xxwidgets_forms.h>

typedef struct file_search {
    xx_io_device *file;
    const char *text;
    size_t length;
    int64_t size, next, match;
    int level, read_error;
} file_search;

/* Bound the work between UI polls. Overlap the ranges so a UTF-8 match
 * split across two reads is still found at its original file offset. */
static xxwidgets_status search_step(void *user, int stop, xx_pd_struct *progress, int *finished)
{
    file_search *search = user;
    const int64_t remaining = search->size - search->next;
    const int64_t block = 4 * 1024 * 1024;
    int64_t count = remaining < block ? remaining : block;
    *finished = 1;
    if (stop || count < (int64_t)search->length) return XXWIDGETS_OK;
    search->match = xx_io_find_bytes(search->file, search->next, count, search->text, search->length, NULL);
    if (search->match >= 0) return XXWIDGETS_OK;
    if (xx_io_tell(search->file) != search->next + count) search->read_error = 1;
    else if (count < remaining) {
        search->next += count - (int64_t)search->length + 1;
        xx_pd_set_current(progress, search->level, (uint64_t)search->next);
        *finished = 0;
    }
    return XXWIDGETS_OK;
}

xxwidgets_status gui_file_search_show(xxwidgets_widget *owner, const char *path)
{
    char text[4096] = {0};
    xxwidgets_form_field field = {CDIE_TR("Text (UTF-8)"), text, sizeof(text), 0, 0};
    xx_pd_struct progress = xx_pd_init();
    file_search search = {0};
    xxwidgets_status status;
    int accepted = 0;
    if (!owner || !path || !*path) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_form_dialog(owner, CDIE_TR("Search"), &field, 1, &accepted);
    if (status != XXWIDGETS_OK || !accepted) return status;
    if (!text[0]) return xxwidgets_text_dialog(owner, CDIE_TR("Search"), CDIE_TR("Enter text to search for."));

    search.text = text;
    search.length = xx_rt_strlen(text);
    search.match = -1;
    search.file = xx_io_file_open(path, "rb");
    if (search.file && (search.size = xx_io_total_size(search.file)) >= 0) {
        search.level = xx_pd_enter_level(&progress, (uint64_t)search.size, CDIE_TR("Searching"));
        status = xxwidgets_process_dialog(owner, CDIE_TR("Search"), &progress, search_step, &search);
        xx_pd_leave_level(&progress, search.level);
    } else search.read_error = 1;
    if (search.file) xx_io_close(search.file);
    if (status != XXWIDGETS_OK || progress.is_stop) return status;
    if (search.read_error) return gui_error_show_file(owner, CDIE_TR("Search"), CDIE_N_("Cannot search %s."), path, NULL);
    if (search.match < 0) return xxwidgets_text_dialog(owner, CDIE_TR("Search"), CDIE_TR("Text not found."));
    return gui_hex_view_show_at(owner, path, (uint64_t)search.match, search.length);
}
