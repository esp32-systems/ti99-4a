// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_video.c
//      Purpose :   Turning lines into the picture, on core 1
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//      The machine queues each line, as colour numbers. A task on core 1 makes the display's lines from it. The PC does it at once. A
//      line the same as it was in the last frame isn't drawn.
//
//      It is 256 x 192 with 32 of the border each side and 24 above and below, shown 3 x 3, so 960 x 720 of the display's 1280 x 720.
//

#include <string.h>
#include <stdlib.h>
#include "common_module.h"
#include "display_module.h"
#include "ti4_module.h"
#ifndef RUNTIME
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#endif

#define SCALE           (3)
#define WIDTH           (TMS_LINE_PIXELS * SCALE)
#define LEFT            ((DSP_WIDTH - WIDTH) / 2 * DSP_BYTES_PER_PIXEL)
#define TOP             ((DSP_HEIGHT - TMS_DISPLAY_LINES * SCALE) / 2)

static volatile bool redraw = true;                                                 // The next frame, all of it
static MCHLINE *seen;                                                               // What is on the display
static uint32_t colours[16];

static void *_Allocate(int size) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    return heap_caps_calloc(1,size,MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
    #endif
}

static void _MakeColours(void) { for (int i = 0;i < 16;i++) colours[i] = TMSGetColour(i); }

/**
 * @brief      Draw a line, if it isn't what is there already. 4 pixels are 12 of the display's, so 9 words.
 */
static void KEEPINRAM(_Do)(const MCHLINE *l) {
    static bool all = false;
    if (l->line == 0) { all = redraw;redraw = false; }
    if (!all && memcmp(&seen[l->line],l,sizeof(MCHLINE)) == 0) return;
    memcpy(&seen[l->line],l,sizeof(MCHLINE));
    uint8_t *buffer = DSPRowBuffer();
    uint32_t *to = (uint32_t *)(buffer + LEFT);
    for (int x = 0;x < TMS_LINE_PIXELS / 2;x += 2,to += 9) {
        const uint32_t a = colours[l->pixels[x] >> 4],b = colours[l->pixels[x] & 15],c = colours[l->pixels[x+1] >> 4],d = colours[l->pixels[x+1] & 15];
        to[0] = a | (a << 24);to[1] = (a >> 8) | (a << 16);to[2] = (a >> 16) | (b << 8);
        to[3] = b | (b << 24);to[4] = (b >> 8) | (c << 16);to[5] = (c >> 16) | (c << 8);
        to[6] = c | (d << 24);to[7] = (d >> 8) | (d << 16);to[8] = (d >> 16) | (d << 8);
    }
    DSPRowOutput(buffer,LEFT,WIDTH * DSP_BYTES_PER_PIXEL,TOP + l->line * SCALE,SCALE);
}

// *******************************************************************************************
//
//                                          The queue
//
// *******************************************************************************************

#ifdef RUNTIME

static bool _QueueInitialise(void) { return true; }
void VIDLine(const MCHLINE *l) { _Do(l); }
bool VIDReady(void) { return true; }
void VIDFlush(void) { }

#else

#define JOBS            (256)                                                       // More than a frame, and a power of 2
#define WAKE_AT         (8)                                                         // Waking the task costs more than queueing.
#define VIDEO_CORE      (1)
#define VIDEO_PRIORITY  (3)                                                         // Below the sound's and USB's

static MCHLINE *jobs;
static uint32_t added = 0,taken = 0;                                                // Ever
static bool sleeping = false;
static TaskHandle_t task = NULL;

#define GET(v)      __atomic_load_n(&(v),__ATOMIC_SEQ_CST)
#define SET(v,n)    __atomic_store_n(&(v),n,__ATOMIC_SEQ_CST)

static void KEEPINRAM(_Task)(void *arg) {
    while (true) {
        while (taken != GET(added)) { _Do(&jobs[taken % JOBS]);SET(taken,taken + 1); }
        SET(sleeping,true);                                                         // None : sleep, unless one came just now
        if (taken == GET(added)) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        SET(sleeping,false);
    }
}

static void KEEPINRAM(_Wake)(void) { if (GET(sleeping)) xTaskNotifyGive(task); }

void KEEPINRAM(VIDLine)(const MCHLINE *l) {
    if (added - GET(taken) >= JOBS) { _Wake();while (added - GET(taken) >= JOBS) { } }
    memcpy(&jobs[added % JOBS],l,sizeof(MCHLINE));
    SET(added,added + 1);
    if (l->line == TMS_DISPLAY_LINES - 1 || added - GET(taken) >= WAKE_AT) _Wake();
}

bool KEEPINRAM(VIDReady)(void) { return GET(taken) == GET(added); }

/**
 * @brief      Wait until everything queued is drawn, as the frame buffer is wanted.
 */
void VIDFlush(void) {
    if (xTaskGetCurrentTaskHandle() == task) return;                                // (It is the drawing that wants it.)
    _Wake();
    while (!VIDReady()) vTaskDelay(1);
}

static bool _QueueInitialise(void) {
    jobs = _Allocate(JOBS * sizeof(MCHLINE));
    if (jobs == NULL) return false;
    xTaskCreatePinnedToCore(_Task,"video",4096,NULL,VIDEO_PRIORITY,&task,VIDEO_CORE);
    DSPSetWait(VIDFlush);
    return true;
}

#endif

bool VIDInitialise(void) {
    seen = _Allocate(TMS_DISPLAY_LINES * sizeof(MCHLINE));
    _MakeColours();
    return seen != NULL && _QueueInitialise();
}

void VIDRedraw(void) { redraw = true; }

// *******************************************************************************************
//
//                                      What is written on it
//
// *******************************************************************************************

/**
 * @brief      A row, 0-23, as text. BASIC's characters are 96 more than they should be. Any that aren't text are full stops.
 */
void VIDScreenText(int row,char *text) {
    const int columns = (TMSGetRegister(1) & 0x10) ? 40 : 32;
    const uint16_t names = (TMSGetRegister(2) & 15) << 10;
    for (int x = 0;x < columns;x++) {
        uint8_t c = TMSPeekVRAM(names + row * columns + x);
        if (c >= 0x80 && c < 0xE0) c -= 0x60;
        text[x] = (c >= 32 && c < 127) ? c : '.';
    }
    text[columns] = '\0';
}

bool VIDShows(const char *find) {
    char text[41];
    for (int row = 0;row < 24;row++) {
        VIDScreenText(row,text);
        if (strstr(text,find) != NULL) return true;
    }
    return false;
}
