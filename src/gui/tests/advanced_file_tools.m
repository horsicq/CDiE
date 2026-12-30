/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* Cocoa integration test for the Advanced grid and shared action dispatcher.
 * A stored ZIP containing just README.txt. No database or preferences needed. */
#import <Cocoa/Cocoa.h>
#include "../gui_main_actions.h"
#include <stdio.h>
#include <string.h>

static const unsigned char readme_zip[] =
    "PK\x03\x04\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00"
    "\x18\xa7\x55\x7b\x0e\x00\x00\x00\x0e\x00\x00\x00\x0a\x00\x00\x00"
    "README.txt" "Hello, world!\n"
    "PK\x01\x02\x14\x03\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00"
    "\x18\xa7\x55\x7b\x0e\x00\x00\x00\x0e\x00\x00\x00\x0a\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x00\x00\x00\x00"
    "README.txt"
    "PK\x05\x06\x00\x00\x00\x00\x01\x00\x01\x00\x38\x00\x00\x00\x36\x00\x00\x00\x00\x00";

/* Keep the test windows from taking focus from another application. */
@interface AdvancedToolsApplication : NSApplication
@end
@implementation AdvancedToolsApplication
- (BOOL)setActivationPolicy:(NSApplicationActivationPolicy)policy
{
    return [super setActivationPolicy:policy == NSApplicationActivationPolicyRegular ? NSApplicationActivationPolicyAccessory : policy];
}
- (void)activateIgnoringOtherApps:(BOOL)ignore { (void)ignore; }
@end

static const struct {
    int id;
    NSString *title;
} tools[] = {{XXWIDGETS_DIE_TOOL_MIME, @"MIME"}, {XXWIDGETS_DIE_TOOL_VISUALIZATION, @"Visualization"}, {XXWIDGETS_DIE_TOOL_SEARCH, @"Search"}};

static xxwidgets_die_main_panel *panel;
static xxwidgets_widget *owner;
static xxwidgets_die_action pending;
static NSString *expected_title;
static int opened;

#define CHECK(condition)                                                                                                           \
    do {                                                                                                                           \
        if (!(condition)) [NSException raise:@"Advanced tools" format:@"%@, line %d, %s", expected_title, __LINE__, #condition];     \
    } while (0)

static void on_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    xxwidgets_die_action action;
    (void)app;
    (void)user;
    if (xxwidgets_die_main_panel_handle_event(panel, event, &action) && action.id != XXWIDGETS_DIE_ACTION_NONE) {
        CHECK(pending.id == XXWIDGETS_DIE_ACTION_NONE);
        pending = action;
    }
}

static void on_error(void *user, const char *message)
{
    (void)user;
    [NSException raise:@"Advanced tools" format:@"%@, %s", expected_title, message];
}

static void click(NSButton *button)
{
    CHECK([button isKindOfClass:[NSButton class]] && button.enabled);
    CHECK(![button isHiddenOrHasHiddenAncestor] && !NSIsEmptyRect(button.visibleRect));
    [button performClick:nil];
}

static id control(xxwidgets_widget *window, xxwidgets_kind kind, NSString *title)
{
    for (size_t i = 0; i < xxwidgets_widget_child_count(window); ++i) {
        xxwidgets_widget *child = xxwidgets_widget_child(window, i);
        if (xxwidgets_widget_kind(child) != kind || !xxwidgets_widget_is_visible(child)) continue;
        NSView *view = xxwidgets_widget_native_handle(child);
        if (!title || [[(NSButton *)view title] isEqual:title]) return view;
    }
    return nil;
}

static int inspect_dialog(xxwidgets_widget *window, void *user)
{
    NSWindow *dialog = xxwidgets_widget_native_handle(window);
    (void)user;
    CHECK(!opened && dialog.isVisible && [dialog.title isEqual:expected_title]);
    CHECK(dialog.parentWindow == (NSWindow *)xxwidgets_widget_native_handle(owner));
    CHECK(!xxwidgets_widget_is_enabled(owner));
    opened = 1;
    if (pending.value == XXWIDGETS_DIE_TOOL_MIME) {
        /* The body of xxwidgets_text_dialog is an AppKit text view. */
        NSTextView *body = nil;
        for (NSView *view in dialog.contentView.subviews)
            if ([view isKindOfClass:NSScrollView.class]) body = [(NSScrollView *)view documentView];
        CHECK([body isKindOfClass:NSTextView.class] && [body.string isEqual:@"application/zip"]);
    } else if (pending.value == XXWIDGETS_DIE_TOOL_VISUALIZATION) {
        NSView *canvas = control(window, XXWIDGETS_CANVAS, nil);
        CHECK(canvas && !NSIsEmptyRect(canvas.visibleRect));
    } else {
        NSTextField *field = control(window, XXWIDGETS_EDIT, nil);
        CHECK(field.editable && field.enabled && !NSIsEmptyRect(field.visibleRect));
        CHECK(control(window, XXWIDGETS_BUTTON, @"OK"));
    }
    click(control(window, XXWIDGETS_BUTTON, pending.value == XXWIDGETS_DIE_TOOL_SEARCH ? @"Cancel" : @"Close"));
    return 0;
}

static void run_test(const char *path)
{
    xxwidgets_app *app;
    xxwidgets_config config = {XXWIDGETS_BACKEND_NATIVE, on_event, NULL};
    gui_main_hooks hooks = {.error = on_error};
    expected_title = @"Main panel";
    CHECK(xxwidgets_app_create(&config, &app) == XXWIDGETS_OK);
    xxwidgets_app_set_create_hidden(app, 1);
    CHECK(xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, "Advanced tools", (xxwidgets_rect){4, 3, 116, 34}, &owner) == XXWIDGETS_OK);
    xxwidgets_app_set_create_hidden(app, 0);
    CHECK(xxwidgets_die_main_panel_create(owner, XXWIDGETS_DIE_MAIN_PANEL_TAG_FILTERS, &panel) == XXWIDGETS_OK);
    CHECK(xxwidgets_widget_set_visible(owner, 1) == XXWIDGETS_OK);
    CHECK(xxwidgets_app_set_modal_poll(app, inspect_dialog, NULL) == XXWIDGETS_OK);
    xxwidgets_file_name_bar *bar = xxwidgets_die_main_panel_file_name_bar(panel);
    xxwidgets_button_grid *grid = xxwidgets_die_main_panel_tools(panel);
    xxwidgets_side_panel *side = xxwidgets_die_main_panel_side_panel(panel);
    for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); ++i) {
        xxwidgets_widget *widget = xxwidgets_button_grid_button(grid, tools[i].id);
        CHECK(widget && !xxwidgets_widget_is_visible(widget) && !xxwidgets_widget_is_enabled(widget));
    }
    CHECK(xxwidgets_file_name_bar_set_loaded_path(bar, path) == XXWIDGETS_OK);
    CHECK(xxwidgets_die_main_panel_set_loaded(panel, 1) == XXWIDGETS_OK);
    click(xxwidgets_widget_native_handle(xxwidgets_side_panel_control(side, XXWIDGETS_DIE_SIDE_ADVANCED)));
    CHECK(xxwidgets_app_poll(app, 0) == XXWIDGETS_OK);
    CHECK(pending.id == XXWIDGETS_DIE_ACTION_ADVANCED_CHANGED && pending.value == 1);
    CHECK(xxwidgets_die_main_panel_get_advanced(panel));

    for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); ++i) {
        expected_title = tools[i].title;
        xxwidgets_widget *widget = xxwidgets_button_grid_button(grid, tools[i].id);
        NSButton *button = xxwidgets_widget_native_handle(widget);
        CHECK(xxwidgets_widget_is_enabled(widget) && [button.toolTip isEqual:expected_title]);
        pending.id = XXWIDGETS_DIE_ACTION_NONE;
        opened = 0;
        click(button);
        CHECK(xxwidgets_app_poll(app, 0) == XXWIDGETS_OK);
        CHECK(pending.id == XXWIDGETS_DIE_ACTION_TOOL && pending.value == tools[i].id);
        CHECK(gui_main_run_action(owner, panel, path, &pending, &hooks));
        CHECK(opened && xxwidgets_widget_is_enabled(owner) && button.enabled && !button.window.childWindows.count);
        printf("%s opened and closed\n", expected_title.UTF8String);
    }
    CHECK(xxwidgets_file_name_bar_set_loaded_path(bar, NULL) == XXWIDGETS_OK);
    CHECK(xxwidgets_die_main_panel_set_loaded(panel, 0) == XXWIDGETS_OK);
    for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); ++i)
        CHECK(!xxwidgets_widget_is_enabled(xxwidgets_button_grid_button(grid, tools[i].id)));
    CHECK(xxwidgets_die_main_panel_destroy(panel) == XXWIDGETS_OK);
    panel = NULL;
    CHECK(xxwidgets_widget_destroy(owner) == XXWIDGETS_OK);
    CHECK(xxwidgets_app_destroy(app) == XXWIDGETS_OK);
}

int main(void)
{
    @autoreleasepool {
        [AdvancedToolsApplication sharedApplication];
        NSString *name = [NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"zip"];
        NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:name];
        NSData *data = [NSData dataWithBytes:readme_zip length:sizeof(readme_zip) - 1];
        NSError *error = nil;
        if (![data writeToFile:path options:NSDataWritingWithoutOverwriting error:&error]) {
            fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
            return 1;
        }
        int result = 0;
        @try {
            run_test(path.UTF8String);
        } @catch (NSException *exception) {
            fprintf(stderr, "%s\n", exception.reason.UTF8String);
            result = 1;
        }
        if (![[NSFileManager defaultManager] removeItemAtPath:path error:&error]) {
            fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
            return 1;
        }
        return result;
    }
}
