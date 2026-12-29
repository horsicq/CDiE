/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "gui_zip.h"
#include "gui_backend.h"
#include "gui_error.h"
#include "app/cdie_translation.h"
#include <xxfclib/buf/xx_buf.h>
#include <xxfclib/formats/archive/zip/xx_zip.h>
#include <xxfclib/list/xx_list.h>
#include <xxfclib/strings/xx_string.h>
#include <xxwidgets/xxwidgets_codeview.h>
#include <xxwidgets/xxwidgets_disk_write.h>
#include <xxwidgets/xxwidgets_forms.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct zip_member {
    const char *method;
    int64_t offset;
    unsigned int crc;
    char *comment, *text;
} zip_member;

typedef struct zip_details {
    const char *caption;
    int64_t size, directory, directory_size, end;
    char comment[256];
    zip_member *members;
    size_t preview_budget;
} zip_details;

typedef struct zip_job {
    const char *path;
    char *folder; /* Only Unpack writes to disk. */
    zip_details *details; /* Only the main ZIP button collects member metadata and text. */
    xxwidgets_archive_browser_entry *entries;
    size_t count;
} zip_job;

/* Use the same decoded name as the ZIP unpacker. The record's own
 * storage is released as soon as the reader moves to the next member. */
static char *member_name(const xx_archive_record *record)
{
    const wchar_t *wide = xx_archive_record_get_original_name_w(record);
    const char *name;
    if (wide && *wide) return xx_str_unicode_to_utf8(wide);
    name = xx_archive_record_get_original_name(record);
    return name && *name ? xx_str_dup(name) : NULL;
}

/* Preview only small, unencrypted Store/Deflate text files, in memory.
 * Decode the current record so duplicate paths retain their own text. Bound
 * both input and output across the whole dialog, including failed reads. */
static char *preview_text(zip_details *details, const xxwidgets_archive_browser_entry *entry, xx_archive_record_state *state, uint64_t method, uint64_t flags)
{
    const char *suffix = strrchr(entry->path, '.');
    xx_io_device *memory;
    char *text;
    int ok;
    if (entry->is_directory || !suffix || xx_str_icmp(suffix, ".txt") || (flags & 1) || (method != 0 && method != 8) ||
        !entry->size || entry->size > 65536 || entry->packed_size > 131072 || entry->size + entry->packed_size > details->preview_budget)
        return NULL;
    details->preview_budget -= (size_t)(entry->size + entry->packed_size);
    text = malloc((size_t)entry->size + 1);
    if (!text) return NULL;
    memory = xx_io_mem_open(text, (size_t)entry->size);
    ok = memory && xx_zip_unpack_current_archive_record_to_device(state->format, state, memory, NULL);
    if (memory) xx_io_close(memory);
    if (!ok || memchr(text, 0, (size_t)entry->size)) {
        free(text);
        return NULL;
    }
    text[entry->size] = 0;
    return text;
}

static void collect_member(zip_job *job, const xx_archive_record *record, xx_archive_record_state *state)
{
    zip_member *member = job->details->members + job->count;
    uint64_t method = xx_archive_record_get_meta_u64(record, XX_META_ID_COMPRESSION_METHOD, UINT64_MAX);
    uint64_t flags = xx_archive_record_get_meta_u64(record, XX_META_ID_FLAGS, 0);
    const char *comment = xx_archive_record_get_meta_str(record, XX_META_ID_COMMENT);
    member->method = gui_backend_zip_method(method, flags);
    member->crc = (unsigned int)xx_archive_record_get_meta_u64(record, XX_META_ID_CRC32, 0);
    member->offset = record->header_offset;
    member->comment = comment ? xx_str_dup(comment) : NULL;
    member->text = preview_text(job->details, job->entries + job->count, state, method, flags);
}

/* Files copies just the directory. Unpack streams each member directly
 * through the ZIP reader, with its normal no-overwrite policy. */
static xxwidgets_status visit_zip(void *user, xx_pd_struct *pd, xxwidgets_disk_write_reporter *reporter)
{
    zip_job *job = user;
    xx_io_device *device = xx_io_file_open(job->path, "rb");
    xx_zip *zip = device ? xx_zip_create(device, 0) : NULL;
    Abstractformat *format = zip ? xx_zip_to_format(zip) : NULL;
    xx_archive_record_state *state = NULL;
    xx_list_t options;
    xx_io_extract_scope scope = {0};
    int scoped = 0;
    uint64_t bytes = 0;
    xxwidgets_status status = XXWIDGETS_UNAVAILABLE;

    xx_list_init(&options, sizeof(xx_meta), xx_meta_free_elem);
    if (!format) goto done;
    if (job->folder) {
        xx_meta path;
        xx_meta_init(&path, XX_META_ID_OPT_UNPACK_PATH);
        if (!xx_var_set_str(&path.var, job->folder) || !xx_list_append(&options, &path)) {
            xx_meta_cleanup(&path);
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto done;
        }
        scoped = xx_io_extract_begin(&scope, job->folder);
        if (!scoped) goto done;
    }
    state = xx_format_create_archive_records_reading(format, &options, pd);
    if (!state || zip->directory_damaged || state->total_records < 0) goto done;
    if (job->details) {
        zip_details *details = job->details;
        details->size = xx_io_total_size(device);
        details->directory = zip->cd_offset;
        details->directory_size = zip->cd_size;
        details->end = zip->eocd_offset;
        snprintf(details->comment, sizeof(details->comment), "%s", xx_zip_get_comment(zip));
        details->preview_budget = 1024 * 1024;
        if (state->total_records > INT_MAX - 3) goto done;
        if (state->total_records) {
            details->members = calloc((size_t)state->total_records, sizeof(*details->members));
            if (!details->members) {
                status = XXWIDGETS_OUT_OF_MEMORY;
                goto done;
            }
        }
    }
    if (!job->folder && state->total_records) {
        if (state->total_records > INT_MAX || (uint64_t)state->total_records > SIZE_MAX / sizeof(*job->entries)) goto done;
        job->entries = calloc((size_t)state->total_records, sizeof(*job->entries));
        if (!job->entries) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto done;
        }
    }
    while (state->has_record) {
        const xx_archive_record *record = xx_format_get_current_archive_record(format, state);
        char *name;
        uint64_t size;
        if (!record || job->count >= (uint64_t)state->total_records || xx_pd_is_stopped(pd)) goto done;
        name = member_name(record);
        if (!name) goto done;
        size = xx_archive_record_get_meta_u64(record, XX_META_ID_UNCOMPRESSED_SIZE, 0);
        if (job->folder) {
            xxwidgets_disk_write_set_file(reporter, name, job->count, (uint64_t)state->total_records, 1);
            xx_str_free(name);
            xx_io_extract_clear();
            if (!xx_format_unpack_current_archive_record(format, state, pd)) {
                if (xx_io_extract_errno() == EEXIST) xx_pd_set_error(pd, XXFC_ERR_IO, CDIE_N_("A file with this name already exists."));
                goto done;
            }
            bytes += size;
            xxwidgets_disk_write_set_bytes(reporter, bytes, 0, 0);
        } else {
            xxwidgets_archive_browser_entry *entry = job->entries + job->count;
            entry->path = name;
            entry->is_directory = xx_archive_record_get_meta_bool(record, XX_META_ID_IS_FOLDER, false);
            entry->size = size;
            entry->packed_size = xx_archive_record_get_meta_u64(record, XX_META_ID_COMPRESSED_SIZE, 0);
            entry->flags = XXWIDGETS_ARCHIVE_SIZE_KNOWN | XXWIDGETS_ARCHIVE_PACKED_SIZE_KNOWN;
            if (job->details) collect_member(job, record, state);
        }
        ++job->count;
        if (!xx_format_archive_record_move_to_next(format, state, pd)) break;
    }
    if (!zip->directory_damaged && job->count == (uint64_t)state->total_records) status = XXWIDGETS_OK;
done:
    if (state) xx_format_free_archive_records_reading(format, state);
    if (scoped) xx_io_extract_end(&scope);
    xx_list_cleanup(&options);
    if (zip) xx_zip_free(zip);
    if (device) xx_io_close(device);
    return status;
}

/* Tree order: ZIP, central directory, one node per member, end record. */
static xxwidgets_status show_node(void *user, size_t index, xxwidgets_widget *inspector, xxwidgets_widget *strings)
{
    zip_job *job = user;
    const zip_details *details = job->details;
    char size[32], packed[32], offset[32], count[32], crc[16];
    xx_buf_t text;
    xxwidgets_status status;
    const char *fallback = job->path;
    xx_buf_init(&text);
    if (index >= 2 && index < job->count + 2) {
        const xxwidgets_archive_browser_entry *entry = &job->entries[index - 2];
        const zip_member *member = &details->members[index - 2];
        const char *fields[] = {CDIE_TR("Name"), entry->path, CDIE_TR("Type"), entry->is_directory ? CDIE_TR("Folder") : CDIE_TR("File"),
                                CDIE_TR("Compression"), member->method ? member->method : CDIE_TR("Unknown"), CDIE_TR("Size"), size,
                                CDIE_TR("Packed size"), packed, CDIE_TR("CRC32"), crc, CDIE_TR("Local header offset"), offset};
        snprintf(size, sizeof(size), "%llu", (unsigned long long)entry->size);
        snprintf(packed, sizeof(packed), "%llu", (unsigned long long)entry->packed_size);
        snprintf(crc, sizeof(crc), "%08X", member->crc);
        snprintf(offset, sizeof(offset), "%lld", (long long)member->offset);
        status = xxwidgets_table_set_rows(inspector, fields, sizeof(fields) / sizeof(fields[0]) / 2);
        fallback = entry->path;
        xx_buf_append_str(&text, entry->path);
        if (member->comment) xx_buf_appendf(&text, "\n%s", member->comment);
        if (member->text) xx_buf_appendf(&text, "\n\n%s", member->text);
    } else {
        size_t i;
        snprintf(count, sizeof(count), "%llu", (unsigned long long)job->count);
        if (index == job->count + 2) {
            const char *fields[] = {CDIE_TR("End record offset"), offset, CDIE_TR("Entries"), count};
            snprintf(offset, sizeof(offset), "%lld", (long long)details->end);
            status = xxwidgets_table_set_rows(inspector, fields, 2);
            xx_buf_append_str(&text, details->comment[0] ? details->comment : CDIE_TR("No comment"));
        } else {
            const char *fields[] = {CDIE_TR("Format"), details->caption, CDIE_TR("Path"), job->path, CDIE_TR("File size"), size,
                                    CDIE_TR("Entries"), count, CDIE_TR("Directory offset"), offset, CDIE_TR("Directory size"), packed};
            snprintf(size, sizeof(size), "%lld", (long long)details->size);
            snprintf(offset, sizeof(offset), "%lld", (long long)details->directory);
            snprintf(packed, sizeof(packed), "%lld", (long long)details->directory_size);
            /* The directory node shows just the last three rows. */
            status = index ? xxwidgets_table_set_rows(inspector, fields + 6, 3) : xxwidgets_table_set_rows(inspector, fields, 6);
            if (!index && details->comment[0]) xx_buf_appendf(&text, "%s\n", details->comment);
            for (i = 0; i < job->count && text.size < 1024 * 1024; ++i) xx_buf_appendf(&text, "%s\n", job->entries[i].path);
            if (i < job->count) xx_buf_append_str(&text, "...");
        }
    }
    if (status == XXWIDGETS_OK) {
        status = xx_buf_ok(&text) ? xxwidgets_codeview_set_text(strings, text.data ? text.data : "") : XXWIDGETS_OUT_OF_MEMORY;
        /* A legacy comment or a non-UTF-8 text file must not hide the directory. */
        if (status == XXWIDGETS_INVALID_ARGUMENT) status = xxwidgets_codeview_set_text(strings, fallback);
    }
    xx_buf_free(&text);
    return status;
}

static xxwidgets_status show_details(xxwidgets_widget *owner, zip_job *job)
{
    xxwidgets_tree_node *nodes = calloc(job->count + 3, sizeof(*nodes));
    xxwidgets_status status;
    size_t i, n = 0;
    if (!nodes) return XXWIDGETS_OUT_OF_MEMORY;
    nodes[n++] = (xxwidgets_tree_node){SIZE_MAX, job->details->caption, 1};
    nodes[n++] = (xxwidgets_tree_node){0, job->details->directory >= 0 ? CDIE_TR("Central directory") : CDIE_TR("Entries"), 1};
    for (i = 0; i < job->count; ++i) nodes[n++] = (xxwidgets_tree_node){1, job->entries[i].path, 0};
    if (job->details->end >= 0) nodes[n++] = (xxwidgets_tree_node){0, CDIE_TR("End of central directory"), 0};
    status = xxwidgets_archive_details_dialog(owner, CDIE_TR("Binary"), nodes, n, show_node, job);
    free(nodes);
    return status;
}

static xxwidgets_status show_directory(xxwidgets_widget *owner, const char *path, zip_details *details)
{
    zip_job job = {0};
    xx_pd_struct pd = xx_pd_init();
    xxwidgets_status status;
    size_t i;
    if (!owner || !path || !*path) return XXWIDGETS_INVALID_ARGUMENT;
    job.path = path;
    job.details = details;
    status = visit_zip(&job, &pd, NULL);
    if (status == XXWIDGETS_OK)
        status = details ? show_details(owner, &job) : xxwidgets_archivebrowser_dialog(owner, CDIE_TR("Files"), path, job.entries, job.count);
    else if (status == XXWIDGETS_UNAVAILABLE)
        status = gui_error_show_file(owner, details ? CDIE_TR("Binary") : CDIE_TR("Files"), CDIE_N_("Cannot read the ZIP directory in %s."), path, pd.error_string);
    for (i = 0; i < job.count; ++i) {
        xx_str_free((char *)job.entries[i].path);
        if (details) {
            xx_str_free(details->members[i].comment);
            free(details->members[i].text);
        }
    }
    if (details) free(details->members);
    free(job.entries);
    return status;
}

xxwidgets_status gui_zip_files(xxwidgets_widget *owner, const char *path)
{
    return show_directory(owner, path, NULL);
}

xxwidgets_status gui_zip_details(xxwidgets_widget *owner, const char *path, const char *caption)
{
    zip_details details = {0};
    if (!caption || !*caption) return XXWIDGETS_INVALID_ARGUMENT;
    details.caption = caption;
    return show_directory(owner, path, &details);
}

xxwidgets_status gui_zip_unpack(xxwidgets_widget *owner, const char *path)
{
    zip_job job = {0};
    xxwidgets_disk_write_result result;
    xxwidgets_status status;
    int accepted = 0;
    if (!owner || !path || !*path) return XXWIDGETS_INVALID_ARGUMENT;
    job.path = path;
    status = xxwidgets_file_dialog(owner, XXWIDGETS_FILE_DIALOG_FOLDER, CDIE_TR("Unpack to folder"), NULL, &job.folder, &accepted);
    if (status != XXWIDGETS_OK || !accepted) return status;
    status = xxwidgets_disk_write_run(owner, CDIE_TR("Unpack"), job.folder, visit_zip, &job, &result);
    free(job.folder);
    if (status != XXWIDGETS_OK && result.error[0]) {
        char message[XXWIDGETS_DISK_WRITE_PATH_CAPACITY + 1024];
        cdie_translation_snprintf(message, sizeof(message), CDIE_N_("Could not unpack the ZIP.\n%s\n\n%s\n\nFiles already unpacked were kept."),
                                  result.progress.current_file, CDIE_TR(result.error));
        status = xxwidgets_text_dialog(owner, CDIE_TR("Unpack"), message);
    }
    return status;
}
