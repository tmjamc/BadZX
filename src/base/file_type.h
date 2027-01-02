#ifndef FILE_TYPE_H
#define FILE_TYPE_H

#include <stdint.h>

// The files that BadZX opens and saves, by their extension. They are bits, so several types can be together
#define FILE_TYPE_TAP       0x0001
#define FILE_TYPE_TZX       0x0002
#define FILE_TYPE_PZX       0x0004
#define FILE_TYPE_WAV       0x0008
#define FILE_TYPE_TRD       0x0010
#define FILE_TYPE_SCL       0x0020
#define FILE_TYPE_DSK       0x0040
#define FILE_TYPE_Z80       0x0080
#define FILE_TYPE_SNA       0x0100
#define FILE_TYPE_SZX       0x0200
#define FILE_TYPE_SP        0x0400
#define FILE_TYPE_SEM       0x0800
#define FILE_TYPE_RZX       0x1000
#define FILE_TYPE_POK       0x2000
#define FILE_TYPE_ROM       0x4000
#define FILE_TYPE_CARD      0x8000 // The image of an SD card
#define FILE_TYPE_CSW       0x10000

#define FILE_TYPE_TAPES       (FILE_TYPE_TAP | FILE_TYPE_TZX | FILE_TYPE_PZX | FILE_TYPE_CSW | FILE_TYPE_WAV)
#define FILE_TYPE_BETA_DISKS  (FILE_TYPE_TRD | FILE_TYPE_SCL)
#define FILE_TYPE_SNAPSHOTS   (FILE_TYPE_Z80 | FILE_TYPE_SNA | FILE_TYPE_SZX | FILE_TYPE_SP | FILE_TYPE_SEM)

uint32_t File_type_get(const char* file_name); // 0 if it's another file. Ignores a final .gz

#endif
