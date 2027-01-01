// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_tape.c
//      Purpose :   The cassette recorder
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A tape is a recording, a .wav, and is played and recorded a change at a time, as the console's ROM makes and hears them. It is kept
//      as how long there is between one change and the next, in 8 clocks.
//
//      The program turns its motor on and off, and the console leaves it on. So it turns while that is on, and the program is listening to
//      it, or recording, and stops a quarter of a second after. At its end it waits a second, and then begins again, so what has just been
//      saved can be checked, or loaded, without anybody rewinding it.
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "ti4_module.h"
#include "storage_module.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define UNIT            (8)                                                         // Clocks
#define LONGEST         (65535)                                                     // of them
#define MOST            (4000000)                                                   // Changes : most of an hour
#define RECORDING       (64)                                                        // This many changes are more than an accident
#define CHUNK           (8192)
#define SAVE_RATE       (44100)
#define STOP_AFTER      (MCH_CLOCK / 4)                                             // It isn't being used

static uint16_t *lengths = NULL;                                                    // What is on it
static int count = 0,room = 0;
static char where[MCH_NAME_SIZE] = "";
static bool isOnStorage = false,isChanged = false,turning = false;
static int isFast = 1;
static int at = 0;                                                                  // Which is being played,
static int64_t until = 0;                                                           // when it ends,
static bool level = false;                                                          // and what is heard
static int recorded = 0;                                                            // Changes since it was turned on
static int recordFrom = 0;
static int64_t wroteAt = 0;
static bool motor = false;
static int64_t usedAt = 0;
static bool wrote = false;

static bool _Add(uint32_t clocks) {
    if (count == room) {
        const int wanted = (room == 0) ? 65536 : room * 2;
        #ifdef RUNTIME
        uint16_t *bigger = realloc(lengths,wanted * sizeof(uint16_t));
        #else
        uint16_t *bigger = heap_caps_realloc(lengths,wanted * sizeof(uint16_t),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        #endif
        if (bigger == NULL || wanted > 2 * MOST) return false;
        lengths = bigger;room = wanted;
    }
    const uint32_t n = clocks / UNIT;
    lengths[count++] = (n < 1) ? 1 : (n > LONGEST) ? LONGEST : n;
    return true;
}

// *******************************************************************************************
//
//                                      As it turns
//
// *******************************************************************************************

bool TAPIsTurning(void) { return turning && where[0] != '\0'; }
int TAPPosition(void) { return (count == 0) ? 0 : (int)((int64_t)at * 100 / count); }
void TAPRewind(void) { at = 0;until = 0;level = false; }

/**
 * @brief      Go on to this time.
 */
static void KEEPINRAM(_Advance)(int64_t now) {
    if (!turning || recorded > 0) return;
    while (now >= until) {
        if (at >= count) {                                                          // Its end
            if (count == 0 || now < until + MCH_CLOCK) return;
            at = 0;until = now;
        }
        level = !level;
        AUDWrite(SOUND_AUDIO,level,until);
        until += lengths[at++] * UNIT;
    }
}

/**
 * @brief      What was recorded goes where the tape was, and what is after it is gone.
 */
static void _EndRecording(int64_t now) {
    if (recorded >= RECORDING) { _Add(now - wroteAt);isChanged = true;at = count;level = false; }
    recorded = 0;
}

/**
 * @brief      It turns when it is looked at or written to, until it hasn't been for a while.
 */
static inline void _Use(int64_t now) {
    if (!turning) { turning = true;until = now;recorded = 0; }
    usedAt = now;
}

static void _Stop(int64_t now) {
    _Advance(now);
    turning = false;
    _EndRecording(now);
    AUDWrite(SOUND_AUDIO,0,now);
}

void TAPMotor(bool on,int64_t now) {
    motor = on;
    if (!on && turning) _Stop(now);
}

bool KEEPINRAM(TAPRead)(int64_t now) {
    if (!motor || where[0] == '\0') return level;
    _Use(now);_Advance(now);
    return level;
}

void KEEPINRAM(TAPWrite)(bool bit,int64_t now) {
    if (bit == wrote) return;
    wrote = bit;
    if (!motor || where[0] == '\0') return;
    _Use(now);
    if (recorded == 0) recordFrom = at;                                             // (It isn't written over until it is sure.)
    if (++recorded == RECORDING) { count = recordFrom;_Add(MCH_CLOCK / 8); }        // Its first changes are only the leader's.
    if (recorded > RECORDING) _Add(now - wroteAt);
    wroteAt = now;
}

void TAPReset(void) { turning = motor = false;recorded = 0;wrote = false; }
void TAPSetFast(int on) { isFast = on; }
int TAPGetFast(void) { return isFast; }

/**
 * @brief      Each frame.
 */
void TAPUpdate(void) {
    if (turning && MCHClock() - usedAt > STOP_AFTER) _Stop(usedAt);
    if (isChanged && !turning) TAPSave();
}

// *******************************************************************************************
//
//                                         Recordings
//
// *******************************************************************************************

static int32_t file = -1;                                                           // What is read, or
static const uint8_t *memory;                                                       // where it is
static int memorySize,memoryAt;

static int _Get(uint8_t *to,int size) {
    if (file >= 0) { const int32_t n = FSRead(file,to,size);return (n < 0) ? 0 : n; }
    if (size > memorySize - memoryAt) size = memorySize - memoryAt;
    memcpy(to,memory + memoryAt,size);
    memoryAt += size;
    return size;
}

static uint32_t _Number(const uint8_t *p,int bytes) {
    uint32_t n = 0;
    while (bytes-- > 0) n = (n << 8) | p[bytes];
    return n;
}

/**
 * @brief      The next sample. A change is where it goes past the middle, by a part of how loud it is.
 */
static bool _Hear(float v,float follows,float time) {
    static float middle = 0.0f,last = 0.0f,since = 0.0f,loud = 0.0f;
    static bool isUp = false;
    if (time == 0.0f) { middle = v;last = since = loud = 0.0f;isUp = false;return true; } // Begin
    bool ok = true;
    middle += (v - middle) * follows;
    const float y = v - middle,size = (y < 0.0f) ? -y : y;
    loud = (size > loud) ? size : loud * 0.9998f;
    const float edge = (loud > 600.0f) ? loud * 0.1f : 72.0f,need = isUp ? -edge : edge;
    if (isUp ? y < need : y > need) {                                               // Where between the two samples it was
        const float part = (y == last) ? 0.0f : (y - need) / (y - last);
        const float back = ((part < 0.0f) ? 0.0f : (part > 1.0f) ? 1.0f : part) * time;
        ok = _Add(since + time - back);
        since = back;isUp = !isUp;
    } else since += time;
    last = y;
    return ok;
}

static bool _ReadWave(void) {
    uint8_t *data = malloc(CHUNK);
    if (data == NULL || _Get(data,12) != 12 || memcmp(data,"RIFF",4) != 0 || memcmp(data + 8,"WAVE",4) != 0) { free(data);return false; }
    int channels = 1,rate = SAVE_RATE,bytes = 1;
    while (true) {
        if (_Get(data,8) != 8) { free(data);return false; }
        uint32_t size = _Number(data + 4,4);
        if (memcmp(data,"data",4) == 0) break;
        const bool isFormat = memcmp(data,"fmt ",4) == 0;
        for (size += size & 1;size > 0;) {
            const int n = _Get(data,size > CHUNK ? CHUNK : size);
            if (n <= 0) { free(data);return false; }
            if (isFormat && n >= 16) { channels = _Number(data + 2,2);rate = _Number(data + 4,4);bytes = _Number(data + 14,2) / 8; }
            size -= n;
        }
    }
    bool ok = channels >= 1 && channels <= 2 && bytes >= 1 && bytes <= 2 && rate >= 8000 && rate <= 192000;
    const int step = channels * bytes;
    int n;
    bool isFirst = true;
    while (ok && (n = _Get(data,CHUNK / step * step)) >= step) for (int i = 0;ok && i + step <= n;i += step) {
        const float v = (bytes == 1) ? (data[i] - 128) * 256.0f : (int16_t)_Number(data + i,2);
        if (isFirst) _Hear(v,0.0f,0.0f);
        isFirst = false;
        ok = _Hear(v,0.03f * 44100.0f / rate,(float)MCH_CLOCK / rate);
    }
    free(data);
    return ok;
}

static bool _WriteWave(int32_t h) {
    uint8_t *data = malloc(CHUNK);
    if (data == NULL) return false;
    int64_t clocks = 0,made = 0;
    for (int i = 0;i < count;i++) clocks += lengths[i] * UNIT;
    const uint32_t samples = clocks * SAVE_RATE / MCH_CLOCK,parts[] = { 36 + samples,16,1 | (1 << 16),SAVE_RATE,SAVE_RATE,1 | (8 << 16),samples };
    static const char *names[] = { "RIFF","WAVEfmt ",NULL,NULL,NULL,NULL,"data" };
    int used = 0;
    for (int i = 0;i < 7;i++) {
        const int length = (names[i] != NULL) ? strlen(names[i]) : 0;
        memcpy(data + used,(names[i] != NULL) ? names[i] : "",length);used += length;
        for (int b = 0;b < 4;b++) data[used++] = parts[i] >> (b * 8);
    }
    bool ok = true,up = false;
    clocks = 0;
    for (int i = 0;ok && i < count;i++) {
        clocks += lengths[i] * UNIT;up = !up;
        for (const int64_t end = clocks * SAVE_RATE / MCH_CLOCK;ok && made < end && made < samples;made++) {
            data[used++] = up ? 0xC0 : 0x40;
            if (used == CHUNK) { ok = FSWrite(h,data,used) == used;used = 0; }
        }
    }
    for (;made < samples && used < CHUNK;made++) data[used++] = 0x80;
    ok = ok && FSWrite(h,data,used) == used;
    free(data);
    return ok;
}

// *******************************************************************************************
//
//                                      Putting one in
//
// *******************************************************************************************

const char *TAPWhere(void) { return where; }

static void _Empty(void) {
    TAPSave();
    free(lengths);lengths = NULL;count = room = 0;
    where[0] = '\0';
    isOnStorage = isChanged = false;recorded = 0;
    TAPRewind();
}

static bool _Inserted(const char *name,bool ok) {
    if (!ok) { count = 0;_Empty();return false; }
    snprintf(where,sizeof(where),"%s",name);
    return true;
}

bool TAPInsertData(const char *name,const uint8_t *data,int size) {
    _Empty();
    file = -1;memory = data;memorySize = size;memoryAt = 0;
    return _Inserted(name,_ReadWave());
}

bool TAPInsert(const char *name) {
    char path[MCH_NAME_SIZE];
    snprintf(path,sizeof(path),"%s",name);                                          // (It may be where the last one was.)
    _Empty();
    if (path[0] == '\0') return true;
    file = FSOpenMode(path,FSMODE_READ);
    if (file < 0) return false;
    const bool ok = _ReadWave();
    FSClose(file);file = -1;
    isOnStorage = ok;
    return _Inserted(path,ok);
}

bool TAPNew(char *name,int size) {
    for (int n = 1;n < 1000;n++) {
        snprintf(name,size,"/software/" MCH_NAME "/tape%d.wav",n);
        int32_t h = FSOpenMode(name,FSMODE_READ);
        if (h >= 0) { FSClose(h);continue; }
        FSCreateDirectory("/software");FSCreateDirectory("/software/" MCH_NAME);
        _Empty();
        h = FSOpenMode(name,FSMODE_WRITE | FSMODE_CREATE);
        if (h < 0) return false;
        const bool ok = _WriteWave(h);
        return FSClose(h) >= 0 && ok && TAPInsert(name);
    }
    return false;
}

void TAPSave(void) {
    if (!isChanged || !isOnStorage) { isChanged = false;return; }
    isChanged = false;
    const int32_t h = FSOpenMode(where,FSMODE_WRITE | FSMODE_CREATE);
    if (h < 0) { LOG("Can't write %s",where);return; }
    if (!_WriteWave(h)) LOG("Can't write all of %s",where);
    FSClose(h);
}
