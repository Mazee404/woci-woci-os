#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Play a short four-note chime on the speaker. */
esp_err_t audio_speaker_test(void);

/* Record about two seconds from the PDM microphone and play the voice back
   on the speaker (DC offset removed, quiet recordings amplified). */
esp_err_t audio_record_playback(void);

/* Capture ~250 ms from the PDM microphone.
   Returns the peak sample (0..32767) or -1 on error. */
int audio_mic_test(int *rms_out);
