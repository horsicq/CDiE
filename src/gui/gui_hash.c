/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "app/cdie_translation.h"
#include "gui_hash.h"
#include "app/cdie_memory_map.h"
#include "gui_error.h"
#include <xxfclib/io/xx_io.h>
#include <xxfclib/rt/xx_rt.h>
#include <xxwidgets/xxwidgets_process.h>
#include <xxfclib/threads/xx_threads.h>

static void entries(const cdie_hash_data *data, xxwidgets_hash_entry *rows)
{
    size_t i;
    for (i = 0; i < CDIE_HASH_COUNT; ++i) rows[i] = (xxwidgets_hash_entry){data->entries[i].algorithm, data->entries[i].value};
}
xxwidgets_status gui_hash_set_data(xxwidgets_hash *view, const char *path, const cdie_hash_data *data)
{
    xxwidgets_hash_entry rows[CDIE_HASH_COUNT];
    if (!view || !data || !path) return XXWIDGETS_INVALID_ARGUMENT;
    entries(data, rows);
    return xxwidgets_hash_set_data(view, path, data->size, rows, CDIE_HASH_COUNT);
}
typedef struct hash_session {
    const char *path;
    uint64_t file_size;
} hash_session;

static xxwidgets_status reload_hash(xxwidgets_widget *owner, xxwidgets_hash *view, uint64_t offset, uint64_t size, size_t method, void *user);

static xxwidgets_status show_hash(xxwidgets_widget *owner, const char *path, const cdie_hash_data *data, const cdie_memory_map_data *map)
{
    hash_session session = {path, data->size};
    xxwidgets_hash_entry rows[CDIE_HASH_COUNT];
    xxwidgets_hash_region regions[CDIE_MEMORY_MAP_MAX_RECORDS];
    xxwidgets_hash_source source = {regions, 0, reload_hash, &session};
    entries(data, rows);
    if (map && map->file_size == data->size) {
        for (size_t i = 0; i < map->count; ++i) {
            const xx_memory_record *r = map->records + i;
            if (r->is_virtual || r->is_invisible || r->offset < 0 || r->size <= 0) continue;
            /* A map name can contain arbitrary bytes. Keep offsets selectable
             * even when a label cannot be displayed as plain text. */
            const char *name = r->name;
            for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
                if (*p < 32 || *p > 126) {
                    name = "";
                    break;
                }
            regions[source.count++] = (xxwidgets_hash_region){*name ? name : CDIE_TR("Data"), (uint64_t)r->offset, (uint64_t)r->size};
        }
    }
    return xxwidgets_hash_dialog_ex(owner, CDIE_TR("Hash"), path, data->size, rows, CDIE_HASH_COUNT, &source);
}
typedef struct hash_job {
    const char *path;
    cdie_hash_data *data;
    cdie_memory_map_data *map;
    uint64_t file_size, offset, size;
    int range;
    char *error;
    xx_mutex_t *lock;
    xx_pd_struct work, snapshot;
    int ok, stop, done;
} hash_job;
static bool observe_hash(const xx_pd_struct *progress, void *user)
{
    hash_job *job = user;
    int stop;
    xx_mutex_lock(job->lock);
    job->snapshot = *progress;
    stop = job->stop;
    xx_mutex_unlock(job->lock);
    return stop != 0;
}
static int hash_worker(void *user)
{
    hash_job *job = user;
    xx_pd_observer previous = xx_pd_set_observer(&job->work, observe_hash, job);
    if (job->range) {
        xx_io_device *file = xx_io_file_open(job->path, "rb");
        if (file) {
            /* Keep offsets in the original file's bounds. A changed size
             * requires reopening the dialog to obtain a new region list. */
            if (xx_io_total_size(file) == (int64_t)job->file_size) {
                xx_io_device *part = xx_io_sub_open_ro(file, (int64_t)job->offset, (int64_t)job->size);
                if (part) {
                    job->ok = cdie_hash_read_device(part, &job->work, &job->data, &job->error);
                    xx_io_close(part);
                }
            }
            xx_io_close(file);
        }
    } else {
        job->ok = cdie_hash_read(job->path, &job->work, &job->data, &job->error);
        if (job->ok && !job->work.is_stop) {
            /* Region metadata is optional. A file without a readable map
             * still supports explicit ranges and whole-file hashing. */
            char *error = NULL;
            cdie_memory_map_read(job->path, &job->work, &job->map, &error);
            xx_rt_free(error);
        }
    }
    xx_pd_set_observer(previous.progress, previous.callback, previous.user_data);
    xx_mutex_lock(job->lock);
    job->snapshot = job->work;
    job->done = 1;
    xx_mutex_unlock(job->lock);
    return 0;
}
static xxwidgets_status hash_progress(void *user, int stop_requested, xx_pd_struct *progress, int *finished)
{
    hash_job *job = user;
    xx_mutex_lock(job->lock);
    if (stop_requested) job->stop = 1;
    *progress = job->snapshot;
    *finished = job->done;
    xx_mutex_unlock(job->lock);
    return XXWIDGETS_OK;
}
static xxwidgets_status load_hash(xxwidgets_widget *owner, const char *path, xxwidgets_hash *view, uint64_t file_size, uint64_t offset, uint64_t size, size_t method)
{
    hash_job job = {0};
    xx_pd_struct progress = xx_pd_init();
    xx_thread_t *thread;
    xxwidgets_status status;
    int joined;
    if (!owner || !path || !*path) return XXWIDGETS_INVALID_ARGUMENT;
    if (method > CDIE_HASH_COUNT || offset > file_size || size > file_size - offset) return XXWIDGETS_INVALID_ARGUMENT;
    job.path = path;
    job.range = view != NULL;
    job.file_size = file_size;
    job.offset = offset;
    job.size = size;
    job.work = xx_pd_init();
    job.snapshot = job.work;
    job.lock = xx_mutex_create();
    if (!job.lock) return XXWIDGETS_OUT_OF_MEMORY;
    thread = xx_thread_create(hash_worker, &job);
    if (!thread) {
        xx_mutex_destroy(job.lock);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    status = xxwidgets_process_dialog(owner, CDIE_TR("Calculating Hash"), &progress, hash_progress, &job);
    if (status != XXWIDGETS_OK) {
        xx_mutex_lock(job.lock);
        job.stop = 1;
        xx_mutex_unlock(job.lock);
    }
    joined = xx_thread_join(thread, NULL);
    xx_mutex_destroy(job.lock);
    if (!joined) status = XXWIDGETS_PLATFORM_ERROR;
    else if (status == XXWIDGETS_OK && (job.work.is_stop || progress.is_stop)) status = view ? XXWIDGETS_UNAVAILABLE : XXWIDGETS_OK;
    else if (status == XXWIDGETS_OK && view) {
        if (!job.ok) status = XXWIDGETS_PLATFORM_ERROR;
        else {
            xxwidgets_hash_entry rows[CDIE_HASH_COUNT];
            entries(job.data, rows);
            status = xxwidgets_hash_set_range(view, path, file_size, offset, size, method ? rows + method - 1 : rows, method ? 1 : CDIE_HASH_COUNT);
        }
    } else if (status == XXWIDGETS_OK && job.ok) status = show_hash(owner, path, job.data, job.map);
    else if (status == XXWIDGETS_OK)
        status = gui_error_show_file(owner, CDIE_TR("Hash"), CDIE_N_("Cannot calculate the hashes of %s."), path, job.error);
    xx_rt_free(job.map);
    xx_rt_free(job.data);
    xx_rt_free(job.error);
    return status;
}

static xxwidgets_status reload_hash(xxwidgets_widget *owner, xxwidgets_hash *view, uint64_t offset, uint64_t size, size_t method, void *user)
{
    hash_session *session = user;
    return load_hash(owner, session->path, view, session->file_size, offset, size, method);
}

xxwidgets_status gui_hash_show(xxwidgets_widget *owner, const char *path)
{
    return load_hash(owner, path, NULL, 0, 0, 0, 0);
}
