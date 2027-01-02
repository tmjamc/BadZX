#ifndef U_PD_765_A_INTERNAL_H
#define U_PD_765_A_INTERNAL_H

// Shared by u_pd_765_a.c (the controller and its drives) and u_pd_765_a_dsk.c (the disks and their .dsk files)

#include <stdint.h>
#include <stdbool.h>
#include "u_pd_765_a.h"

// Of a sector, from its N
static inline uint16_t UPD_sector_bytes(uint8_t n)
{
    return (uint16_t)(128u << (n > 8 ? 8 : n));
}

// Both are NULL if it can't be read or there is no memory
UPD_Disk* UPD_read_dsk(const char* file_name);
UPD_Disk* UPD_create_empty_disk(void); // Formatted, without a file

bool UPD_write_dsk(UPD_Disk* disk, const char* file_name); // It's the file of the disk from then on
void UPD_free_disk(UPD_Disk* disk);

#endif
