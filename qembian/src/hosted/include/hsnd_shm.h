/* Hosted EKA2: the mixed speaker stream the hosted syborg-snd writes for a host player
 * (Android AudioTrack, or any reader of HOST_SND). Original work for qembian.
 *
 * Layout, little-endian:
 *   0x00 magic 'HSND'     0x04 version 1     0x08 rate (48000)     0x0c channels (2)
 *   0x10 ring frames      0x14 write frames (guest)               0x18 read frames (host)
 *   0x1c master volume    0x20 route         0x24 flags (bit 0 = guest mapped)
 *   0x28 underruns        0x2c mixed frames
 *   0x100 PCM: ring frames of interleaved S16 stereo
 *
 * The guest mixes syborg-snd slots (PCM already scaled by the firmware's own volume) plus the
 * modem key-tone beep, applies MASTER_VOLUME, and writes the result here. The host plays it and
 * advances read frames. Guest READ_POS follows that consumption while the host is reading. */
#ifndef HSND_SHM_H
#define HSND_SHM_H

#define HSND_MAGIC     0x444e5348u	/* 'HSND' */
#define HSND_VERSION   1u
#define HSND_RATE      48000u
#define HSND_CHANNELS  2u
#define HSND_FRAMES    8192u
#define HSND_PCM_OFF   0x100u
#define HSND_FILE_BYTES (HSND_PCM_OFF + HSND_FRAMES * HSND_CHANNELS * 2u)

enum {
	HSND_W_MAGIC = 0, HSND_W_VERSION = 1, HSND_W_RATE = 2, HSND_W_CHANNELS = 3,
	HSND_W_FRAMES = 4, HSND_W_WRITE = 5, HSND_W_READ = 6, HSND_W_MASTER = 7,
	HSND_W_ROUTE = 8, HSND_W_FLAGS = 9, HSND_W_UNDER = 10, HSND_W_MIXED = 11
};

#endif
