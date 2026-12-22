/*
 * llm-chat — PSRAM Application for RetroESP32-P4 Launcher
 *
 * A starting point for an LLM chat PAPP. Copy this folder, change the id and name,
 * and adapt the main loop to use your LLM inference code.
 *
 *   python papp-sdk/tools/papp_build.py --name llm-chat --src apps/llm-chat/main.c libc=True
 *   -> build/apps/llm-chat/llm-chat.papp
 *
 *   Copy the resulting .papp to /sd/roms/papp/ on the SD card.
 *   The launcher will detect it and add it to the PAPP section.
 *
 *   Use the W1.58A8 model from p-for-llm: model_ple in Flash (XIP), tokenizer in PSRAM.
 *   24 MB free PSRAM available — your model (~1.4 MB PSRAM) fits with room to spare.
 */

#include <stdio.h>

#include "papp/papp.h"
#include "papp/ui.h"

/* Manifest: app identity as seen by the launcher.
 * .id   — unique reverse-domain style identifier
 * .name — display name on the launcher home screen
 * .version — from version.txt, or PAPP_APP_VERSION default "1.0.0"
 * .main_stack — stack size needed by main(); 8192 is safe for LLM loops
 */
PAPP_MANIFEST(.id = "you.llm-chat",
              .name = "LLM Chat",
              .version = PAPP_APP_VERSION,
              .main_stack = 8192);

/* --------------------------------------------------------------------- *
 * Minimal LLM chat loop.
 *
 * TODO: Replace the placeholder loop with your actual LLM inference code.
 * - Use papp_log() instead of printf
 * - Use papp_delay_ms() instead of vTaskDelay / esp_timer
 * - Use papp_alloc() / papp_free() for dynamic memory (or keep newlib malloc if libc=True)
 * - Read touch via the launcher services (see phase 2 adaptation)
 * - Write frame via svc->display_write_frame_custom()
 * - ------------------------------------------------------------------- */

/* Simple counter for demonstration */
static int s_taps;

/* Entry point — the launcher calls this and blocks until it returns. */
int main(void)
{
    papp_log_info("LLM Chat PAPP starting... (v%s)", PAPP_APP_VERSION);

    /* Open the UI subsystem — this initializes display, touch, etc.
     * Returns NULL if no display is attached. */
    papp_surface_t *s = ui_open();
    if (!s)
    {
        papp_log_error("No display detected — running headless");
        /* Even without a display, we can still run; just enter the loop below. */
        s = NULL;
    }

    /* Main loop — runs until the user requests exit (physical BACK or MENU). */
    while (!papp_exit_requested())
    {
        /* --- Touch input (if display/touch available) --- */
        if (s)
        {
            /* Read touch events from the last frame; act() is called for each tap. */
            ui_touch(s, NULL); /* TODO: implement per-app touch handling */
        }

        /* --- LLM inference placeholder --- */
        /* TODO: Call your LLM inference function here.
         *  - Load tokenizer + active layers from PSRAM
         *  - Process user input / generate response
         *  - Display response using svc->display_write_frame_custom()
         *  - - - - - - - - - - - - - - - - - - - - - - - - - - - }*/

        /* --- UI rendering --- */
        if (s)
        {
            /* Clear to background color */
            ui_begin(s);

            /* Title */
            ui_text_l(ui_large, 40, 70, "LLM Chat", UI_C_TEXT);

            /* Status line */
            char status[64];
            snprintf(status, sizeof status, "Taps: %d  Free: %d KB",
                     s_taps,
                     (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
            ui_text_l(ui_small, 40, 106, status, UI_C_DIM);

        /* --- Exit hint --- */
            ui_text_l(ui_small, 40, 442, "BACK: exit", UI_C_FAINT);

            ui_end(s);
        }

        /* Small delay — 16 ms ≈ 60 FPS; the launcher will still process events. */
        papp_delay_ms(16);
        s_taps++;
    }

    /* Clean exit — launcher returns to home screen. */
    papp_log_info("LLM Chat PAPP exiting.");
    return 0;
}