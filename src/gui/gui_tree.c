/* Copyright (c) 2026 hors<horsicq@gmail.com> · SPDX-License-Identifier: MIT */
#include "gui_tree.h"
#include "app/cdie_translation.h"
#include "gui_backend.h"
#include "gui_error.h"
#include <xxwidgets/die_engine/xxwidgets_die_signature_editor.h>
#ifdef CDIE_HAVE_SIGNATURE_DEBUGGER
#include <xxwidgets/die_engine/xxwidgets_die_signature_debug_die_engine.h>
#include <xxwidgets/die_engine/xxwidgets_die_signature_debugger.h>
#endif
#include <xxwidgets/xxwidgets_process.h>
#include <xxwidgets/xxwidgets_scan_directory.h>
#include <xxfclib/rt/xx_rt.h>
#include <stdio.h>
#include <xxfclib/threads/xx_threads.h>
#include <stdlib.h>
#include <string.h>

enum {
    MARK_SIGNATURE = 0,
    MARK_INFO,
    MARK_COUNT
};

typedef struct tree_buffer {
    xxwidgets_tree_node *nodes;
    xxwidgets_tree_color *colors;
    char **names, **signatures; /* per node; NULL on group rows */
    unsigned int *marks;
    xx_scan_color_category *categories;
    size_t count, capacity, detections;
} tree_buffer;

static gui_scan_page_values g_tree_preferences;
static int g_tree_preferences_ready;

static xxwidgets_tree_color category_color(xx_scan_color_category category, const gui_scan_page_values *preferences)
{
    if (!preferences->highlight || category < XX_SCAN_COLOR_UNKNOWN || category >= XX_SCAN_COLOR_COUNT)
        return (xxwidgets_tree_color){UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    xx_scan_color_record light = preferences->colors.records[category], dark = preferences->dark_colors.records[category];
    return (xxwidgets_tree_color){light.foreground, light.background, dark.foreground, dark.background};
}

static void tree_preferences_init(void)
{
    if (g_tree_preferences_ready) return;
    memset(&g_tree_preferences, 0, sizeof(g_tree_preferences));
    g_tree_preferences.highlight = 1;
    xx_scan_color_options_init(&g_tree_preferences.colors, 0);
    xx_scan_color_options_init(&g_tree_preferences.dark_colors, 1);
    g_tree_preferences_ready = 1;
}

enum {
    PENDING_NONE = 0,
    PENDING_MARK,
    PENDING_SIGNATURES,
    PENDING_DIRECTORY,
    PENDING_LOG,
    PENDING_TIMINGS
};

/* The rows of the tree on screen, the last scan's file and log, and what a
 * button press waits on. */
static struct {
    tree_buffer rows;
    char *path, *log;
    int type_id;
    const xxwidgets_widget *tree;
    xxwidgets_scan_panel *panel;
    size_t pending_node;
    int pending_mark, pending;
    gui_backend_timing *timings;
    size_t timing_count;
    uint32_t engine_id;
    int completed, profiling;
} g_marks = {.pending_mark = -1};

/* Keep the completed scan's own profiling state. Changing preferences only
 * affects the next scan. The worker and cache do not borrow these rows. */
static void remember_timings(gui_backend_scan_info *info)
{
    gui_backend_free_timings(g_marks.timings, g_marks.timing_count);
    g_marks.completed = info != NULL;
    g_marks.profiling = info && info->profiling;
    g_marks.engine_id = info ? info->engine_id : 0;
    g_marks.timings = info ? info->timings : NULL;
    g_marks.timing_count = info ? info->timing_count : 0;
    if (info) {
        info->timings = NULL;
        info->timing_count = 0;
    }
}

static void free_rows(tree_buffer *rows)
{
    for (size_t i = 0; i < rows->count; ++i) {
        free((void *)rows->nodes[i].text);
        free(rows->names[i]);
        free(rows->signatures[i]);
    }
    free(rows->nodes);
    free(rows->colors);
    free(rows->names);
    free(rows->signatures);
    free(rows->marks);
    free(rows->categories);
    memset(rows, 0, sizeof(*rows));
}

static char *copy_text(const char *text)
{
    char *copy = text ? malloc(strlen(text) + 1) : NULL;
    if (copy) strcpy(copy, text);
    return copy;
}

xxwidgets_status gui_tree_set_scan_preferences(const gui_scan_page_values *values)
{
    xxwidgets_tree_color *colors = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    static const char *const labels[MARK_COUNT] = {"S", "?"};
    int selected = -1;
    if (!values || (values->highlight != 0 && values->highlight != 1)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < XX_SCAN_COLOR_COUNT; ++i) {
        const xx_scan_color_record records[2] = {values->colors.records[i], values->dark_colors.records[i]};
        for (size_t j = 0; j < 2; ++j)
            if ((records[j].foreground > UINT32_C(0xffffff) && records[j].foreground != UINT32_MAX) ||
                (records[j].background > UINT32_C(0xffffff) && records[j].background != UINT32_MAX))
                return XXWIDGETS_INVALID_ARGUMENT;
    }
    tree_preferences_init();
    if (g_marks.tree && g_marks.rows.count) {
        xxwidgets_widget *tree = (xxwidgets_widget *)g_marks.tree;
        colors = malloc(g_marks.rows.count * sizeof(*colors));
        if (!colors) return XXWIDGETS_OUT_OF_MEMORY;
        (void)xxwidgets_widget_get_value(tree, &selected);
        for (size_t i = 0; i < g_marks.rows.count; ++i) {
            colors[i] = category_color(g_marks.rows.categories[i], values);
            (void)xxwidgets_treeview_get_expanded(tree, i, &g_marks.rows.nodes[i].expanded);
        }
        status = xxwidgets_treeview_set_colored_nodes(tree, g_marks.rows.nodes, colors, g_marks.rows.count);
        if (status == XXWIDGETS_OK) status = xxwidgets_treeview_set_marks(tree, labels, MARK_COUNT, g_marks.rows.marks, g_marks.rows.count);
        if (status == XXWIDGETS_OK) {
            memcpy(g_marks.rows.colors, colors, g_marks.rows.count * sizeof(*colors));
            (void)xxwidgets_widget_set_value(tree, selected);
        } else {
            (void)xxwidgets_treeview_set_colored_nodes(tree, g_marks.rows.nodes, g_marks.rows.colors, g_marks.rows.count);
            (void)xxwidgets_treeview_set_marks(tree, labels, MARK_COUNT, g_marks.rows.marks, g_marks.rows.count);
            (void)xxwidgets_widget_set_value(tree, selected);
        }
        free(colors);
    }
    if (status == XXWIDGETS_OK) g_tree_preferences = *values;
    return status;
}

/* The worker scans with its own progress object, work. xx_pd_struct has plain
 * counters, so the UI never reads it: an observer bound on the worker copies
 * it into snapshot under lock and returns the UI's stop request, as
 * xxwidgets_process_dialog expects. Everything below lock is shared. */
typedef struct scan_job {
    const char *path;
    int type_id;
    tree_buffer buffer;
    char *report, *type;
    gui_backend_scan_info info;
    int ok;
    xx_pd_struct work;
    xx_mutex_t *lock;
    xx_pd_struct snapshot;
    int stop, done;
} scan_job;

static int grow(void **array, size_t size, size_t capacity)
{
    void *grown = realloc(*array, capacity * size);
    if (!grown) return 0;
    *array = grown;
    return 1;
}

static int collect_node(size_t parent, const char *text, const char *category, const gui_backend_detection *detection, void *user)
{
    tree_buffer *buffer = user;
    char *copy, *name = NULL, *signature = NULL;
    if (buffer->count == buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity * 2 : 16;
        if (capacity < buffer->capacity || capacity > SIZE_MAX / sizeof(xxwidgets_tree_node)) return 0;
        if (!grow((void **)&buffer->nodes, sizeof(*buffer->nodes), capacity) || !grow((void **)&buffer->colors, sizeof(*buffer->colors), capacity) ||
            !grow((void **)&buffer->names, sizeof(*buffer->names), capacity) || !grow((void **)&buffer->signatures, sizeof(*buffer->signatures), capacity) ||
            !grow((void **)&buffer->categories, sizeof(*buffer->categories), capacity) || !grow((void **)&buffer->marks, sizeof(*buffer->marks), capacity))
            return 0;
        buffer->capacity = capacity;
    }
    copy = copy_text(text);
    if (detection) {
        name = copy_text(detection->name);
        signature = detection->signature ? copy_text(detection->signature) : NULL;
    }
    if (!copy || (detection && (!name || (detection->signature && !signature)))) {
        free(copy);
        free(name);
        free(signature);
        return 0;
    }
    buffer->nodes[buffer->count] = (xxwidgets_tree_node){parent, copy, 1};
    buffer->categories[buffer->count] = category[0] ? xx_scan_type_to_color_category(category) : XX_SCAN_COLOR_COUNT;
    buffer->colors[buffer->count] = category_color(buffer->categories[buffer->count], &g_tree_preferences);
    buffer->names[buffer->count] = name;
    buffer->signatures[buffer->count] = signature;
    buffer->marks[buffer->count++] = detection ? (1u << MARK_SIGNATURE | 1u << MARK_INFO) : 0; /* DIE ScanItem: S and ? on every record row */
    if (category[0]) ++buffer->detections;
    return 1;
}

/* Worker thread, after each progress update and at each stop check. */
static bool observe_progress(const xx_pd_struct *progress, void *user)
{
    scan_job *job = user;
    int stop;
    xx_mutex_lock(job->lock);
    job->snapshot = *progress;
    stop = job->stop;
    xx_mutex_unlock(job->lock);
    return stop != 0;
}

static int scan_worker(void *arg)
{
    scan_job *job = arg;
    xx_pd_observer previous = xx_pd_set_observer(&job->work, observe_progress, job);
    job->ok = gui_backend_scan_tree(job->path, job->type_id, collect_node, &job->buffer, &job->report, &job->type, &job->info, &job->work);
    xx_pd_set_observer(previous.progress, previous.callback, previous.user_data);
    xx_mutex_lock(job->lock);
    job->snapshot = job->work;
    job->done = 1;
    xx_mutex_unlock(job->lock);
    return 0;
}

/* UI thread: an xxwidgets_process_update_fn. */
static xxwidgets_status update_progress(void *user, int stop_requested, xx_pd_struct *progress, int *finished)
{
    scan_job *job = user;
    xx_mutex_lock(job->lock);
    if (stop_requested) job->stop = 1;
    *progress = job->snapshot;
    *finished = job->done;
    xx_mutex_unlock(job->lock);
    return XXWIDGETS_OK;
}

int gui_tree_scan(xxwidgets_widget *owner, xxwidgets_scan_panel *panel, const char *path, int type_id, char **type, int *cancelled)
{
    scan_job job = {0};
    xx_pd_struct progress = xx_pd_init();
    xx_thread_t *thread;
    long long started = xx_rt_clock_ms();
    int ok;
    tree_preferences_init();
    if (type) *type = NULL;
    if (cancelled) *cancelled = 0;
    job.path = path;
    job.type_id = type_id;
    job.work = xx_pd_init();
    job.snapshot = job.work;
    job.lock = xx_mutex_create();
    if (!job.lock) return 0;
    /* The script interpreter recurses. macOS gives secondary threads only
     * 512 KiB, so ask for at least what a main thread gets (Windows reserves). */
    thread = xx_thread_create_ex(scan_worker, &job, 8u * 1024u * 1024u);
    if (!thread) {
        xx_mutex_destroy(job.lock);
        return 0;
    }
    /* BUSY (inside an input callback or another modal form) returns before
     * starting, so the scan simply runs to its end; any other failure has
     * already passed the worker a stop request. Either way, join it. */
    if (owner) (void)xxwidgets_process_dialog(owner, CDIE_TR("Scanning"), &progress, update_progress, &job);
    ok = xx_thread_join(thread, NULL) && job.ok;
    xx_mutex_destroy(job.lock);
    if (cancelled) *cancelled = job.work.is_stop;
    if (ok && panel) ok = xxwidgets_scan_panel_set_tree(panel, job.buffer.nodes, job.buffer.colors, job.buffer.count, job.buffer.detections, job.report) == XXWIDGETS_OK;
    if (ok && panel) {
        /* The facts and time DIE shows around the tree, and the log behind Log. */
        (void)xxwidgets_scan_panel_set_file_info(panel, job.info.endianness, job.info.mode, job.info.architecture, job.info.type);
        (void)xxwidgets_scan_panel_set_elapsed(panel, xx_rt_clock_ms() - started);
    }
    if (ok && panel) {
        /* Labels as DIE draws them; the rows stay for the button presses. */
        static const char *const labels[MARK_COUNT] = {"S", "?"};
        xxwidgets_widget *tree = xxwidgets_scan_panel_control(panel, XXWIDGETS_SCAN_PANEL_RESULTS);
        char *copy = copy_text(path);
        /* The new tree is visible even if installing its marks fails. */
        gui_tree_reset();
        remember_timings(&job.info);
        if (copy && xxwidgets_treeview_set_marks(tree, labels, MARK_COUNT, job.buffer.marks, job.buffer.count) == XXWIDGETS_OK) {
            g_marks.rows = job.buffer;
            memset(&job.buffer, 0, sizeof(job.buffer));
            g_marks.path = copy;
            g_marks.type_id = type_id;
            g_marks.tree = tree;
            g_marks.log = copy_text(job.info.log);
        } else free(copy);
    }
    if (ok && type) {
        *type = job.type;
        job.type = NULL;
    }
    free_rows(&job.buffer);
    gui_backend_free(job.report);
    gui_backend_free(job.type);
    gui_backend_free(job.info.log);
    gui_backend_free_timings(job.info.timings, job.info.timing_count);
    return ok;
}

uint32_t gui_tree_last_engine_id(void)
{
    return g_marks.engine_id;
}

void gui_tree_reset(void)
{
    remember_timings(NULL);
    free_rows(&g_marks.rows);
    free(g_marks.path);
    free(g_marks.log);
    g_marks.path = g_marks.log = NULL;
    g_marks.tree = NULL;
    g_marks.pending = PENDING_NONE;
}

xxwidgets_status gui_tree_clear(xxwidgets_scan_panel *panel, int keep_file_info)
{
    xxwidgets_status status = keep_file_info ? xxwidgets_scan_panel_set_tree(panel, NULL, NULL, 0, 0, "") : xxwidgets_scan_panel_clear(panel);
    if (status != XXWIDGETS_OK) return status;
    gui_tree_reset();
    if (keep_file_info) (void)xxwidgets_scan_panel_set_elapsed(panel, -1);
    return XXWIDGETS_OK;
}

int gui_tree_event(xxwidgets_scan_panel *panel, const xxwidgets_event *event)
{
    const xxwidgets_widget *tree = panel ? xxwidgets_scan_panel_control(panel, XXWIDGETS_SCAN_PANEL_RESULTS) : NULL;
    static const struct {
        xxwidgets_scan_panel_control_id control;
        int pending;
    } buttons[] = {{XXWIDGETS_SCAN_PANEL_SIGNATURES, PENDING_SIGNATURES}, {XXWIDGETS_SCAN_PANEL_DIRECTORY, PENDING_DIRECTORY},
                   {XXWIDGETS_SCAN_PANEL_LOG, PENDING_LOG}, {XXWIDGETS_SCAN_PANEL_ELAPSED, PENDING_TIMINGS}};
    size_t i;
    if (!event || event->type != XXWIDGETS_EVENT_CLICK || !tree) return 0;
    for (i = 0; i < sizeof(buttons) / sizeof(buttons[0]); ++i)
        if (event->widget == xxwidgets_scan_panel_control(panel, buttons[i].control)) {
            g_marks.panel = panel;
            g_marks.pending = buttons[i].pending;
            return 1;
        }
    if (event->widget != tree) return 0;
    /* Only presses on the rows this module put there, in this tree. */
    if (tree == g_marks.tree && event->value >= 0 && (size_t)event->value < g_marks.rows.count && event->x >= 0 && event->x < MARK_COUNT &&
        (g_marks.rows.marks[event->value] >> event->x & 1u)) {
        g_marks.pending_node = (size_t)event->value;
        g_marks.pending_mark = event->x;
        g_marks.pending = PENDING_MARK;
    }
    return 1;
}

typedef struct run_target {
    const char *path;
    int type_id;
    xx_scan_options settings;
} run_target;

/* The signature editor's Run, for the signature at path: its result text
 * belongs to the editor's heap. */
static xxwidgets_status run_edited(const char *source, const char *path, char **result, void *user)
{
    const run_target *target = user;
    char *text = NULL;
    int ok = 0;
    if (target->path) ok = gui_backend_run_signature(target->path, target->type_id, path, source, &target->settings, &text);
    *result = copy_text(!target->path     ? CDIE_TR("Scan a file first: Run executes the signature on it.")
                        : text && text[0] ? text
                        : ok              ? CDIE_TR("Nothing detected.")
                                          : CDIE_TR("Cannot scan the file."));
    gui_backend_free(text);
    return *result ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
}

#ifdef CDIE_HAVE_SIGNATURE_DEBUGGER
static xxwidgets_status debug_source(const char *name, char **source, void *user)
{
    return xxwidgets_die_signature_debug_die_engine_source(user, name, source);
}

/* The signature editor's Debug: its text on the scanned file, step by step.
 * Breakpoints and watches stay for the next time. */
static xxwidgets_status debug_edited(xxwidgets_widget *owner, const char *source, const char *path, void *user)
{
    static xxwidgets_die_signature_debugger_state *state;
    const run_target *target = user;
    xxwidgets_die_signature_debug_die_config config = {0};
    xxwidgets_die_signature_debug_die_engine *engine = NULL;
    xx_scan_options options;
    xxwidgets_status status;
    char *decompiled;
    if (!target->path) return xxwidgets_text_dialog(owner, CDIE_TR("Signature debugger"), CDIE_TR("Scan a file first: Debug runs the signature on it."));
    if (!gui_backend_debug_target(target->type_id, &config.database, &options, &config.file_type)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!state) (void)xxwidgets_die_signature_debugger_state_create(&state);
    config.input_path = target->path;
    /* The step debugger remains single-input. */
    options.deep_scan = target->settings.deep_scan;
    options.verbose = target->settings.verbose;
    options.heuristic_scan = target->settings.heuristic_scan;
    options.profiling = target->settings.profiling;
    options.show_type = target->settings.show_type;
    options.show_version = target->settings.show_version;
    options.show_info = target->settings.show_info;
    config.options = &options;
    status = xxwidgets_die_signature_debug_die_engine_create(&config, &engine);
    if (status != XXWIDGETS_OK) return status;
    decompiled = gui_backend_signature_decompiled(path);
    status = xxwidgets_die_signature_debugger_dialog(owner, CDIE_TR("Signature debugger"), xxwidgets_die_signature_debug_die_engine_session(engine),
                                                     decompiled ? decompiled : source, path && path[0] ? path : "untitled.sg", debug_source, engine, state);
    gui_backend_free(decompiled);
    xxwidgets_die_signature_debug_die_engine_destroy(engine);
    return status;
}
#else
#define debug_edited NULL
#endif

/* Entry index of the Signatures window: its source, or a note where a
 * compiled database has none. */
static xxwidgets_status load_signature(size_t index, char **source, const char **path, void *user)
{
    char *text;
    (void)user;
    if (!gui_backend_signature_entry((int)index, NULL, path)) return XXWIDGETS_INVALID_ARGUMENT;
    text = gui_backend_signature_source(*path);
    *source = copy_text(text ? text : CDIE_TR("// The source of this signature is not available: its database is compiled.\n"));
    gui_backend_free(text);
    return *source ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
}

/* Every loaded signature, signature (a database path) or the first shown. */
static xxwidgets_status signatures_window(xxwidgets_widget *owner, const char *signature)
{
    int count = gui_backend_signature_count(), i;
    size_t selected = 0;
    const char **names;
    run_target target = {g_marks.path, g_marks.type_id, {0}};
    /* Match the Qt editor defaults for every new window. */
    target.settings.deep_scan = target.settings.verbose = target.settings.heuristic_scan = true;
    target.settings.profiling = target.settings.show_type = target.settings.show_version = target.settings.show_info = true;
    xxwidgets_status status;
    if (count <= 0) return XXWIDGETS_UNAVAILABLE;
    names = malloc((size_t)count * sizeof(*names));
    if (!names) return XXWIDGETS_OUT_OF_MEMORY;
    for (i = 0; i < count; ++i) {
        const char *path = NULL;
        if (!gui_backend_signature_entry(i, &names[i], &path)) {
            free(names);
            return XXWIDGETS_PLATFORM_ERROR;
        }
        if (signature && path && !strcmp(path, signature)) selected = (size_t)i;
    }
    status = xxwidgets_die_signatures_dialog_options(owner, CDIE_TR("Signatures"), names, (size_t)count, selected, load_signature, run_edited, debug_edited, &target.settings, &target);
    free(names);
    return status;
}

typedef struct directory_out {
    xxwidgets_scan_directory_task *task;
    xxwidgets_status status;
} directory_out;

static void emit_detection(const char *type, const char *name, const char *version, const char *info, void *user)
{
    directory_out *out = user;
    xxwidgets_scan_result detection = {type, name, version, info};
    if (out->status == XXWIDGETS_OK) out->status = xxwidgets_scan_directory_emit(out->task, &detection);
}

/* One file of a directory scan, on the dialog's worker thread. */
static xxwidgets_status scan_directory_file(xxwidgets_scan_directory_task *task, const char *path, const xxwidgets_scan_options *options, void *user)
{
    directory_out out = {task, XXWIDGETS_OK};
    (void)user;
    if (xxwidgets_scan_directory_cancelled(task)) return XXWIDGETS_OK;
    if (!gui_backend_scan_detections(path, options->flags, options->databases, emit_detection, &out) && out.status == XXWIDGETS_OK) return XXWIDGETS_PLATFORM_ERROR;
    return out.status;
}

static xxwidgets_status directory_window(xxwidgets_widget *owner)
{
    xxwidgets_scan_options options = {XXWIDGETS_SCAN_DEEP | XXWIDGETS_SCAN_HEURISTIC | XXWIDGETS_SCAN_VERBOSE, XXWIDGETS_SCAN_DATABASE_CUSTOM};
    char *folder = copy_text(g_marks.path ? g_marks.path : "");
    xxwidgets_status status;
    if (!folder) return XXWIDGETS_OUT_OF_MEMORY;
    if (g_marks.panel) {
        (void)xxwidgets_scan_panel_get_flags(g_marks.panel, &options.flags);
        (void)xxwidgets_scan_panel_get_databases(g_marks.panel, &options.databases);
    }
    {
        /* Start in the folder of the scanned file, if there is one. */
        char *cut = NULL;
        for (char *s = folder; *s; ++s)
            if (*s == '/' || *s == '\\') cut = s;
        if (cut) *cut = 0;
        else folder[0] = 0;
    }
    status = xxwidgets_scan_directory_dialog(owner, CDIE_TR("Scan directory"), folder, &options, scan_directory_file, NULL);
    free(folder);
    return status;
}

/* "Name" for the search, percent-encoded as a query value. */
static char *search_url(const char *name)
{
    static const char prefix[] = "https://www.google.com/search?q=", hex[] = "0123456789ABCDEF";
    char *url = malloc(sizeof(prefix) + strlen(name) * 3), *out;
    if (!url) return NULL;
    memcpy(url, prefix, sizeof(prefix) - 1);
    out = url + sizeof(prefix) - 1;
    for (const unsigned char *s = (const unsigned char *)name; *s; ++s) {
        if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || strchr("-_.~", *s)) *out++ = (char)*s;
        else {
            *out++ = '%';
            *out++ = hex[*s >> 4];
            *out++ = hex[*s & 15];
        }
    }
    *out = 0;
    return url;
}

/* The status bar line for a window that did not open: a sentence, not the
 * status name ("operation unavailable during callback or polling"). */
static const char *window_failed(char *message, size_t capacity, const char *window, xxwidgets_status status)
{
    if (status == XXWIDGETS_OK) return NULL;
    cdie_translation_snprintf(message, capacity, CDIE_N_("Cannot open %s. %s"), window, gui_error_status_text(status));
    return message;
}

static xxwidgets_status timings_window(xxwidgets_widget *owner)
{
    const char *title = CDIE_TR("Signature timings");
    if (!g_marks.completed)
        return xxwidgets_text_dialog(owner, title, CDIE_TR("Run a scan with Profiling enabled in Options > Scan to see signature timings."));
    if (!g_marks.profiling)
        return xxwidgets_text_dialog(owner, title, CDIE_TR("Profiling was disabled. Enable Profiling in Options > Scan and scan again."));
    if (g_marks.timing_count > SIZE_MAX / sizeof(xxwidgets_scan_timing)) return XXWIDGETS_OUT_OF_MEMORY;
    xxwidgets_scan_timing *rows = g_marks.timing_count ? malloc(g_marks.timing_count * sizeof(*rows)) : NULL;
    if (g_marks.timing_count && !rows) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = 0; i < g_marks.timing_count; ++i) {
        rows[i].script = g_marks.timings[i].script;
        rows[i].duration_ms = g_marks.timings[i].duration_ms;
    }
    xxwidgets_status status = xxwidgets_scan_timings_dialog(owner, rows, g_marks.timing_count);
    free(rows);
    return status;
}

const char *gui_tree_process(xxwidgets_widget *owner)
{
    static char message[512];
    size_t node = g_marks.pending_node;
    int mark = g_marks.pending_mark, pending = g_marks.pending;
    xxwidgets_status status;
    g_marks.pending = PENDING_NONE;
    if (pending == PENDING_TIMINGS) return window_failed(message, sizeof(message), CDIE_TR("Signature timings"), timings_window(owner));
    if (pending == PENDING_SIGNATURES || pending == PENDING_DIRECTORY || pending == PENDING_LOG) {
        const char *window = pending == PENDING_SIGNATURES ? CDIE_TR("Signatures") : pending == PENDING_DIRECTORY ? CDIE_TR("Scan directory") : CDIE_TR("Log");
        if (pending == PENDING_SIGNATURES) status = signatures_window(owner, NULL);
        else if (pending == PENDING_DIRECTORY) status = directory_window(owner);
        else status = xxwidgets_text_dialog(owner, CDIE_TR("Log"), g_marks.log && g_marks.log[0] ? g_marks.log : CDIE_TR("No messages."));
        if (status == XXWIDGETS_UNAVAILABLE && pending == PENDING_SIGNATURES) return CDIE_TR("No signatures loaded.");
        return window_failed(message, sizeof(message), window, status);
    }
    if (pending != PENDING_MARK || mark < 0 || node >= g_marks.rows.count) return NULL;
    if (mark == MARK_SIGNATURE) {
        /* As DIE: the Signatures window, on the script that found the row. */
        status = signatures_window(owner, g_marks.rows.signatures[node]);
        return window_failed(message, sizeof(message), CDIE_TR("Signatures"), status);
    }
    {
        const char *name = g_marks.rows.names[node];
        char *info = gui_backend_info_text(name), *url;
        if (info) {
            status = xxwidgets_text_dialog(owner, name, info);
            gui_backend_free(info);
            return window_failed(message, sizeof(message), name, status);
        }
        url = search_url(name);
        if (!url) return gui_error_status_text(XXWIDGETS_OUT_OF_MEMORY);
        status = xxwidgets_open_url(owner, url);
        /* Without a browser, say where to look instead. */
        if (status == XXWIDGETS_OK) cdie_translation_snprintf(message, sizeof(message), CDIE_N_("No description of %s is bundled; searching the web for it."), name);
        else cdie_translation_snprintf(message, sizeof(message), CDIE_N_("No description of %s is bundled. Search the web: %s"), name, url);
        free(url);
        return message;
    }
}
