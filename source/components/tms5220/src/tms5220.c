// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tms5220.c
//      Purpose :   The TMS5200 / TMS5220 speech synthesizer and its TMS6100 style speech ROM.
//      Date :      19th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Written from TI's TMS 5220 Voice Synthesis Processor Data Manual (1981, WHTech) and the TMS5220C and TMS6100 manuals.
//      The TI-99/4's chip is the TMS5200 (CD2501E), whose tables differ from the manual's. The numbers are those read
//      from its ROM by others, as they are in MAME's tms5110r.hxx (BSD 3 clause : NOTICE).
//
//      Commands (bits 6-4 of a byte written, when not speaking external) :
//          $10 Read Byte       the next read gives the byte at the ROM address (its first
//                              bit in bit 7), and the address moves on.
//          $30 Read and Branch the address becomes the 14 bits held at it.
//          $4n Load Address    a nibble of the address : five, the lowest first.
//          $50 Speak           speak from the ROM at the address.
//          $60 Speak External  bytes written now go into the 16 byte FIFO and are spoken,
//                              until a stop frame, or the FIFO runs empty.
//          $70 Reset           stop.
//      Status (read) : $80 TS talking, $40 BL the FIFO under half full, $20 BE it is empty.
//
//      The ROM file holds each byte as the chip reads it serially : bit 0 first. A frame's
//      fields are made from the bits first bit highest. The FIFO's bytes are read the same
//      way, bit 0 first (Extended BASIC II's SPGET reverses the bits of what Read Byte gives
//      to make speech data the CPU can send).
//
//      A frame is 25ms, 200 samples : energy (4 bits : 0 silence, 15 stop), repeat (1),
//      pitch (6 : 0 unvoiced), then unless repeated K1-K4 (5,5,4,4) and, if voiced, K5-K10
//      (4,4,4,3,3,3). The values move from the last frame's to the new frame's in 8 steps of
//      25 samples, by an eighth three times, a quarter twice, a half twice and then all (at once, when speech starts or stops, or changes between voiced and
//      unvoiced). Voiced, the source is a chirp repeated each pitch period ; unvoiced, noise.
//      It is scaled by the energy and goes through a ten stage lattice filter.
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include "tms5220_module.h"

#define FRAME_SAMPLES   (200)                                                       // 25ms at 8kHz.
#define STEP_SAMPLES    (25)                                                        // An interpolation step.
#define FIFO_SIZE       (16)
#define BUFFER_SIZE     (4096)                                                      // Samples made, not yet output.

#define S_TALK          (0x80)
#define S_LOW           (0x40)
#define S_EMPTY         (0x20)

// *******************************************************************************************
//
//                              The chip's tables
//
// *******************************************************************************************

static const uint8_t energyTable[16] = {
       0,   1,   2,   3,   4,   6,   8,  11,  16,  23,  33,  47,  63,  85, 114,   0
};

static const uint8_t pitchTable[64] = {
       0,  14,  15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,
      29,  30,  31,  32,  34,  36,  38,  40,  41,  43,  45,  48,  49,  51,  54,  55,
      57,  60,  62,  64,  68,  72,  74,  76,  81,  85,  87,  90,  96,  99, 103, 107,
     112, 117, 122, 127, 133, 139, 145, 151, 157, 164, 171, 178, 186, 194, 202, 211
};

static const int16_t k1Table[32] = {                            // All these are / 512.
    -501,-498,-495,-490,-485,-478,-469,-459,-446,-431,-412,-389,-362,-331,-295,-253,
    -207,-156,-102, -45,  13,  70, 126, 179, 228, 272, 311, 345, 374, 399, 420, 437
};

static const int16_t k2Table[32] = {                            // All these are / 512.
    -376,-357,-335,-312,-286,-258,-227,-195,-161,-124, -87, -49, -10,  29,  68, 106,
     143, 178, 212, 243, 272, 299, 324, 346, 366, 384, 400, 414, 427, 438, 448, 506
};

static const int16_t k3to7Table[5][16] = {
    {-407,-381,-349,-311,-268,-218,-162,-102, -39,  25,  89, 149, 206, 257, 302, 341 },
    {-290,-252,-209,-163,-114, -62,  -9,  44,  97, 147, 194, 238, 278, 313, 344, 371 },
    {-318,-283,-245,-202,-156,-107, -56,  -3,  49, 101, 150, 196, 239, 278, 313, 344 },
    {-193,-152,-109, -65, -20,  26,  71, 115, 158, 198, 235, 270, 301, 330, 355, 377 },
    {-254,-218,-180,-140, -97, -53,  -8,  36,  81, 124, 165, 204, 240, 274, 304, 332 }
};

static const int16_t k8to10Table[3][8] = {
    {-205,-112, -10,  92, 187, 269, 336, 387 },
    {-249,-183,-110, -32,  48, 126, 198, 261 },
    {-190,-133, -73, -10,  53, 115, 173, 227 }
};

//
//      The chirp : what the voice box does, each period of the pitch.
//
#define CHIRP_LENGTH    (21)
static const uint8_t chirp[CHIRP_LENGTH] = {
       0,   3,  15,  40,  76, 108, 113,  80,  37,  38,  76,  68,  26,  50,  59,  19,
      55,  26,  37,  31,  29
};

static const uint8_t steps[8] = { 8,8,8,4,4,2,2,1 };                                // It moves by 1/this of what is left.

#define NOISE_LEVEL     (64.0f)                                                     // Unvoiced source, either sign.
#define DAC_MOST        (2047.0f)                                                   // More than this is cut off,
#define OUTPUT_SCALE    (14.0f)                                                 // and this makes it the samples.

// *******************************************************************************************
//
//                                          State
//
// *******************************************************************************************

typedef struct _Parameters {
    float energy,pitch;
    float k[10];
} PARAMETERS;

static const uint8_t *rom = NULL;                                                   // The speech ROM.
static uint32_t romSize = 0;
static uint32_t address;                                                            // Its address,
static int bitPosition;                                                             // and the next bit there.
static int nibbleCount;                                                             // Load Address nibbles so far.

static uint8_t fifo[FIFO_SIZE];                                                     // Speak External's FIFO :
static int fifoHead,fifoCount,fifoBit;                                              // the next byte, the count, its bit.
static bool external;                                                               // Speaking external,
static bool externalWaiting;                                                        // not started yet,
static int waitSamples;                                                             // for this long.

static bool talking;                                                                // Talk status.
static bool stopping;                                                               // The stop frame is being spoken.
static bool readPending;                                                            // The next read is Read Byte's.
static uint8_t readData;
static bool underrun;                                                               // The FIFO ran out in a frame.

static PARAMETERS current,target;                                                   // Now, and at the frame's end.
static bool jump;                                                                   // No interpolation this frame.
static int frameSample;                                                             // 0-199 in the frame.
static int pitchCount;                                                              // Samples into the pitch period.
static uint16_t noise = 0x1FFF;                                                     // Noise shift register.
static float back[11];                                                              // The lattice's backward values.
static uint32_t frameCount;

static int16_t buffer[BUFFER_SIZE];                                                 // Samples made, at 8kHz,
static volatile uint32_t bufferIn,bufferOut;                                        // in and out (counts).
static uint32_t outputStep = 65536,outputPhase;                                     // 8kHz samples an output sample.

// *******************************************************************************************
//
//                                      The speech ROM
//
// *******************************************************************************************

/**
 * @return     The ROM byte at a, as dumped (0 past its end).
 */
static uint8_t _ROMByte(uint32_t a) {
    return (rom != NULL && a < romSize) ? rom[a] : 0;
}

/**
 * @return     A byte as the CPU sees it : its first bit (bit 0) highest.
 */
static uint8_t _Reverse(uint8_t b) {
    b = (uint8_t)((b >> 4) | (b << 4));
    b = (uint8_t)(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
    return (uint8_t)(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
}

/**
 * @return     The next bit of the speech data : from the FIFO speaking external, else the ROM.
 */
static int _Bit(void) {
    int b;
    if (external) {
        if (fifoCount == 0) { underrun = true;return 0; }
        b = (fifo[fifoHead] >> fifoBit) & 1;
        if (++fifoBit == 8) { fifoBit = 0;fifoHead = (fifoHead + 1) % FIFO_SIZE;fifoCount--; }
        return b;
    }
    b = (_ROMByte(address) >> bitPosition) & 1;
    if (++bitPosition == 8) { bitPosition = 0;address++; }
    return b;
}

/**
 * @return     The next n bits, the first highest.
 */
static int _Bits(int n) {
    int v = 0;
    while (n-- > 0) v = (v << 1) | _Bit();
    return v;
}

// *******************************************************************************************
//
//                                          Frames
//
// *******************************************************************************************

/**
 * @brief      Stop talking, quietly.
 */
static void _Stop(void) {
    talking = stopping = external = externalWaiting = false;
    memset(&current,0,sizeof(current));
    memset(back,0,sizeof(back));
}

/**
 * @brief      Read the next frame into target, and set how the values get there.
 */
static void _NextFrame(void) {
    if (stopping) { _Stop();return; }                                               // The stop frame is done.
    bool wasSilent = current.energy == 0,wasVoiced = current.pitch != 0;
    underrun = false;
    int e = _Bits(4);
    if (e == 15 || underrun) {                                                      // Stop : fade over a frame.
        target.energy = 0;
        stopping = true;
    } else if (e == 0) {                                                            // Silence.
        target.energy = 0;
    } else {
        bool repeat = _Bits(1) != 0;
        int p = _Bits(6);
        target.energy = energyTable[e];target.pitch = pitchTable[p];
        if (!repeat) {
            target.k[0] = k1Table[_Bits(5)] / 512.0f;
            target.k[1] = k2Table[_Bits(5)] / 512.0f;
            target.k[2] = k3to7Table[0][_Bits(4)] / 512.0f;
            target.k[3] = k3to7Table[1][_Bits(4)] / 512.0f;
            if (p != 0) {
                for (int i = 2;i < 5;i++) target.k[2+i] = k3to7Table[i][_Bits(4)] / 512.0f;
                for (int i = 0;i < 3;i++) target.k[7+i] = k8to10Table[i][_Bits(3)] / 512.0f;
            } else {
                for (int i = 4;i < 10;i++) target.k[i] = 0;
            }
        }
        if (underrun) { target.energy = 0;stopping = true; }                        // Ran out part way.
    }
    frameCount++;
    if (target.energy == 0) {                                                       // To silence : only the energy
        float energy = target.energy;                                               // fades.
        target = current;target.energy = energy;
        jump = false;
    } else {                                                                        // From silence, or voiced to
        jump = wasSilent || wasVoiced != (target.pitch != 0);                       // unvoiced : at once.
    }
}

/**
 * @brief      Move the values a step (0-7) towards the frame's target.
 */
static void _Interpolate(int step) {
    const float f = 1.0f / steps[step];
    if (jump) { current = target;return; }
    current.energy += (target.energy - current.energy) * f;
    current.pitch += (target.pitch - current.pitch) * f;
    for (int i = 0;i < 10;i++) current.k[i] += (target.k[i] - current.k[i]) * f;
}

/**
 * @return     The next sample of speech (silence if not talking).
 */
static int16_t _Sample(void) {
    if (externalWaiting) {                                                          // Speak External : talk when the
        if (fifoCount >= 9 || (fifoCount > 0 && ++waitSamples > FRAME_SAMPLES)) {   // FIFO is past half, or the CPU
            externalWaiting = false;talking = true;frameSample = 0;                 // has stopped sending.
        }
    }
    if (!talking) return 0;
    if (frameSample % STEP_SAMPLES == 0) {
        if (frameSample == 0) _NextFrame();
        if (!talking) return 0;
        _Interpolate(frameSample / STEP_SAMPLES);
    }
    if (++frameSample == FRAME_SAMPLES) frameSample = 0;

    float source;
    if (target.pitch == 0) {                                                        // Unvoiced : noise.
        int bit = ((noise >> 0) ^ (noise >> 1) ^ (noise >> 3) ^ (noise >> 12)) & 1;
        noise = (uint16_t)(((noise >> 1) | (bit << 12)) & 0x1FFF);
        source = (noise & 1) ? NOISE_LEVEL : -NOISE_LEVEL;
    } else {                                                                        // Voiced : the chirp each period.
        int period = (int)(current.pitch + 0.5f);
        if (pitchCount >= period) pitchCount = 0;
        source = (pitchCount < CHIRP_LENGTH) ? chirp[pitchCount] : 0.0f;
        pitchCount++;
    }
    float f = source * current.energy / 8;                                             // The lattice filter.
    for (int i = 9;i >= 0;i--) {
        f -= current.k[i] * back[i];
        back[i+1] = back[i] + current.k[i] * f;
    }
    back[0] = f;
    f = (f > DAC_MOST) ? DAC_MOST : (f < -DAC_MOST) ? -DAC_MOST : f;
    return (int16_t)(f * OUTPUT_SCALE);
}

// *******************************************************************************************
//
//                                      The CPU's side
//
// *******************************************************************************************

void TMS52SetROM(const uint8_t *data,uint32_t size) {
    rom = data;romSize = size;
}

void TMS52Reset(void) {
    _Stop();
    address = 0;bitPosition = 0;nibbleCount = 0;
    fifoHead = fifoCount = fifoBit = 0;
    readPending = false;
    memset(&target,0,sizeof(target));
    frameSample = pitchCount = 0;
    frameCount = 0;
}

/**
 * @brief      A byte written by the CPU : a command, or speech data when speaking external.
 */
void TMS52Write(uint8_t data) {
    if (external) {                                                                 // Speech data, into the FIFO.
        if (fifoCount < FIFO_SIZE) {
            fifo[(fifoHead + fifoCount) % FIFO_SIZE] = data;
            fifoCount++;
        }
        return;
    }
    if ((data & 0x70) != 0x40) nibbleCount = 0;
    switch (data & 0x70) {
        case 0x10:                                                                  // Read Byte.
            readData = _Reverse(_ROMByte(address));
            address++;bitPosition = 0;
            readPending = true;
            break;
        case 0x30: {                                                                // Read and Branch.
            uint32_t a = ((uint32_t)(_Reverse(_ROMByte(address)) & 0x3F) << 8) | _Reverse(_ROMByte(address + 1));
            address = (address & ~0x3FFFu) | a;bitPosition = 0;
            break;
        }
        case 0x40:                                                                  // Load Address : a nibble.
            if (nibbleCount < 5) {
                int shift = 4 * nibbleCount++;
                address = (address & ~(0xFu << shift)) | ((uint32_t)(data & 0x0F) << shift);
            }
            bitPosition = 0;
            break;
        case 0x50:                                                                  // Speak.
            _Stop();
            memset(&target,0,sizeof(target));
            talking = true;frameSample = 0;pitchCount = 0;
            break;
        case 0x60:                                                                  // Speak External.
            _Stop();
            memset(&target,0,sizeof(target));
            fifoHead = fifoCount = fifoBit = 0;
            external = externalWaiting = true;waitSamples = 0;
            pitchCount = 0;
            break;
        case 0x70:                                                                  // Reset.
            _Stop();
            fifoHead = fifoCount = fifoBit = 0;
            break;
    }
}

/**
 * @return     A byte read by the CPU : Read Byte's, once, or the status.
 */
uint8_t TMS52Read(void) {
    if (readPending) { readPending = false;return readData; }
    uint8_t s = 0;
    if (talking || externalWaiting) s |= S_TALK;
    if (fifoCount < FIFO_SIZE / 2) s |= S_LOW;
    if (fifoCount == 0) s |= S_EMPTY;
    return s;
}

bool TMS52Talking(void) {
    return talking || externalWaiting;
}

uint32_t TMS52Frames(void) {
    return frameCount;
}

// *******************************************************************************************
//
//                                      The output
//
// *******************************************************************************************

/**
 * @brief      Make samples (the machine's time) into the buffer : dropped if it is full.
 */
void TMS52Run(int samples) {
    while (samples-- > 0) {
        int16_t s = _Sample();
        if (bufferIn - bufferOut < BUFFER_SIZE) {
            buffer[bufferIn % BUFFER_SIZE] = s;
            bufferIn++;
        }
    }
}

void TMS52SetSampleRate(int rate) {
    outputStep = (uint32_t)(((uint64_t)TMS52_RATE << 16) / (rate > 0 ? rate : TMS52_RATE));
    outputPhase = 0;
}

/**
 * @return     The next output sample, from the buffer (silence when it is empty).
 */
int16_t TMS52GetSample(void) {
    if (bufferIn == bufferOut) return 0;
    int16_t s = buffer[bufferOut % BUFFER_SIZE];
    outputPhase += outputStep;
    while (outputPhase >= 65536) {
        outputPhase -= 65536;
        if (bufferIn != bufferOut) bufferOut++;
    }
    return s;
}
