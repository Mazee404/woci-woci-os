#pragma once

#include "lvgl.h"
#include "app.h"

void os_start(void);
void os_show(lv_obj_t *scr);
void os_go_home(void);
void os_open(const app_t *app);

/* Run pending navigation. Call right after lv_timer_handler(), outside of
   LVGL callbacks, so the previous screen can be deleted safely. */
void os_service(void);

void os_sleep_now(void);
void os_set_input(void (*rotate)(int delta), void (*confirm)(void));

/* Input dispatch from the main loop. */
void os_input_rotate(int delta);
void os_input_confirm(void);

/* Idle tracking for the automatic sleep timeout. */
void os_note_activity(void);
void os_idle_check(void);
