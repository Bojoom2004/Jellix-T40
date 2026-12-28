#include "include_case.h"
#include "patcher_fs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "act_libs.h"
#include "act_font5x7.h"

#define SCREEN_W 480
#define SCREEN_H 320

static unsigned short framebuffer[SCREEN_W * SCREEN_H];
static int window_handle;
static int dc_handle;
static volatile int selected;
static volatile int app_quit;

static void draw_screen(const char *line1, const char *line2,
                        const char *line3, const char *line4)
{
    act_canvas canvas;

    canvas.px = framebuffer;
    canvas.w = SCREEN_W;
    canvas.h = SCREEN_H;
    memset(framebuffer, 0, sizeof(framebuffer));

    act_cv_text(&canvas, 16, 24, 3,
                ACT_RGB565(255, 255, 255), "JELLIX MANAGER PATCHER");
    act_cv_text(&canvas, 16, 90, 2,
                ACT_RGB565(150, 230, 170), line1);
    act_cv_text(&canvas, 16, 132, 2,
                ACT_RGB565(230, 230, 230), line2);
    act_cv_text(&canvas, 16, 172, 2,
                ACT_RGB565(230, 230, 230), line3);
    act_cv_text(&canvas, 16, 245, 2,
                ACT_RGB565(255, 220, 100), line4);

    if (dc_handle != 0) {
        gui_dc_draw_bitmap_ext(dc_handle,
                               (unsigned char *)framebuffer,
                               0, 0, SCREEN_W, SCREEN_H, 2);
        gui_screen_update();
    }
}

static void window_callback(gui_wm_message_t *message)
{
    if (message->msgid == WM_MSG_KEY) {
        key_event_t *key = (key_event_t *)message->data.p;

        if (key != NULL &&
            (key->type == KEY_TYPE_DOWN ||
             key->type == KEY_TYPE_SHORT_UP)) {
            if (key->val == KEY_OK)
                selected = 1;
            else if (key->val == KEY_RETURN)
                selected = 2;
        }
    } else {
        gui_wm_default_callback(message);
    }
}

static int system_callback(msg_apps_t *message)
{
    if ((int)message->type == MSG_APP_QUIT) {
        msg_reply_t reply;

        memset(&reply, 0, sizeof(reply));
        reply.type = MSG_REPLY_SUCCESS;
        reply_sync_msg(&reply);
        app_quit = 1;
        exit_msg_loop();
    }
    return 0;
}

static void wait_for_exit(void)
{
    msg_apps_t message;

    while (!app_quit && get_msg(&message))
        dispatch_msg(&message);
}

static int ask_delete_backup(void)
{
    msg_apps_t message;

    selected = 0;
    draw_screen("MANAGER RESTORED",
                "Delete backup folder?",
                "A = YES     B = NO",
                "Choose with A or B");

    while (!selected && !app_quit) {
        if (!get_msg(&message))
            break;
        dispatch_msg(&message);
    }
    return selected == 1;
}

int main(int argc, const char **argv)
{
    int has_backup;
    (void)argv;

    patcher_log("APP START");
    if (!act_lib_init(NULL)) {
        patcher_log("FAIL act_lib_init");
        act_lib_deinit();
        return 1;
    }

    patcher_log("act_lib_init OK");
    applib_init(argc, argv, APP_TYPE_GUI);
    patcher_log("applib_init returned");

    window_handle = gui_wm_create_window(
        0, 0, SCREEN_W, SCREEN_H,
        WM_CREATE_SHOW, window_callback, 0);

    if (window_handle != 0) {
        gui_wm_set_focus(window_handle);
        dc_handle = gui_dc_get((unsigned short)window_handle);
    }

    register_sys_dispatcher((sys_msg_proc)system_callback);

    patcher_log("window=%d dc=%d; checking backup", window_handle, dc_handle);
    has_backup = patcher_backup_exists();
    patcher_log("backup_exists=%d", has_backup);

    if (!has_backup) {
        draw_screen("BACKING UP /mnt/diska",
                    "Copying files, then patching",
                    "Do not power off",
                    "Please wait");

        patcher_log("calling backup_and_patch");
        if (patcher_backup_and_patch() == 0) {
            patcher_log("UI result: patch success");
            draw_screen("PATCH COMPLETE",
                        "Backup saved: /mnt/card/bekp",
                        "manager.app patched",
                        "Restart manager to test");
        } else {
            char error_text[40];
            char error_line[48];
            char errno_line[32];
            int error_number = 0;
            patcher_get_error(error_text, sizeof(error_text), &error_number);
            snprintf(error_line, sizeof(error_line), "FAIL: %.32s", error_text);
            snprintf(errno_line, sizeof(errno_line), "errno=%d", error_number);
            draw_screen("PATCH FAILED",
                        error_line,
                        errno_line,
                        "KEEP /mnt/card/bekp");
        }
        wait_for_exit();
    } else {
        draw_screen("RESTORING ORIGINAL",
                    "Restoring manager.app",
                    "Please wait",
                    "");

        if (patcher_restore() != 0) {
            draw_screen("RESTORE FAILED",
                        "Backup retained",
                        "Check /mnt/card/bekp",
                        "Do not delete backup");
            wait_for_exit();
        } else if (ask_delete_backup()) {
            if (patcher_delete_backup() == 0) {
                draw_screen("RESTORED",
                            "Backup deleted",
                            "Original manager restored",
                            "Press system back");
            } else {
                draw_screen("RESTORED",
                            "Backup deletion failed",
                            "Backup retained",
                            "Check SD card");
            }
            wait_for_exit();
        } else {
            draw_screen("RESTORED",
                        "Backup retained",
                        "Original manager restored",
                        "Press system back");
            wait_for_exit();
        }
    }

    patcher_log("APP EXIT");
    unregister_sys_dispatcher();
    if (window_handle != 0)
        gui_wm_delete_window(window_handle);
    applib_quit();
    act_lib_deinit();
    return 0;
}
