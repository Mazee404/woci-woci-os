#pragma once

/* Alarm and timer engine. Call from the main loop; it is cheap and only
   does work about once per second. */
void clock_poll(void);
