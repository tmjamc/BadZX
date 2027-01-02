#include "u_pd_765_a_internal.h"

#include <stdlib.h>
#include <string.h>
#include "str.h"
#include "file.h"
#include "bytes.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define UPD_MAX_FILE_SIZE (64 * 1024 * 1024)

// The format of the +3: 180 KB
#define EMPTY_DISK_TRACKS  40
#define EMPTY_DISK_SECTORS 9
#define EMPTY_DISK_SIZE_N  2 // 512 bytes
#define EMPTY_DISK_GAP3    0x52
#define EMPTY_DISK_FILLER  0xe5

static void free_track(UPD_Track* track)
{
    for (int i = 0; i < track->sector_count; i++)
    {
        free(track->sectors[i].data);
        track->sectors[i].data = NULL;
    }

    track->sector_count = 0;
}

static bool parse_track(UPD_Track* track, const uint8_t* block, size_t available, bool extended)
{
    if (available < 0x100 || memcmp(block, "Track-Info", 10) != 0)
    {
        return false;
    }

    const uint8_t count = block[0x15];
    if (count > UPD_MAX_SECTORS)
    {
        return false;
    }

    track->sector_size_n = block[0x14];
    track->gap3 = block[0x16];
    track->filler = block[0x17];

    size_t pos = 0x100;

    for (int i = 0; i < count; i++)
    {
        const uint8_t* info = block + 0x18 + 8 * i;
        UPD_Sector* sector = &track->sectors[i];

        sector->c = info[0];
        sector->h = info[1];
        sector->r = info[2];
        sector->n = info[3];
        sector->st1 = info[4];
        sector->st2 = info[5];
        sector->size = UPD_sector_bytes(sector->n);

        const uint32_t actual = extended ? bytes_read16(info + 6) : UPD_sector_bytes(track->sector_size_n);
        const uint32_t allocated = actual > sector->size ? actual : sector->size;

        sector->data = (uint8_t*)calloc(allocated, 1);
        if (sector->data == NULL)
        {
            return false;
        }

        track->sector_count = (uint8_t)(i + 1);

        if (pos < available)
        {
            const size_t remaining = available - pos;
            memcpy(sector->data, block + pos, actual < remaining ? actual : remaining);
        }

        pos += actual;
        sector->data_length = actual;
        sector->copies = (uint8_t)((actual >= 2u * sector->size) ? (actual / sector->size > 255 ? 255 : actual / sector->size) : 1);
    }

    return true;
}

static bool parse_dsk(UPD_Disk* disk, const uint8_t* buffer, size_t length)
{
    bool extended;

    if (length < 0x100)
    {
        return false;
    }

    if (memcmp(buffer, "EXTENDED", 8) == 0)
    {
        extended = true;
    }
    else if (memcmp(buffer, "MV - CPC", 8) == 0)
    {
        extended = false;
    }
    else
    {
        return false;
    }

    const int tracks = buffer[0x30];
    const int sides = buffer[0x31];

    if (tracks == 0 || tracks > UPD_MAX_TRACKS || sides == 0 || sides > UPD_MAX_SIDES)
    {
        return false;
    }

    const uint32_t standard_size = bytes_read16(buffer + 0x32);

    if (!extended && standard_size < 0x100)
    {
        return false;
    }

    size_t offset = 0x100;

    for (int track_number = 0; track_number < tracks; track_number++)
    {
        for (int side = 0; side < sides; side++)
        {
            const uint32_t size = extended ? (uint32_t)buffer[0x34 + track_number * sides + side] * 256 : standard_size;

            if (size == 0 || offset >= length)
            {
                continue;
            }

            const size_t available = (length - offset) < size ? (length - offset) : size;

            if (!parse_track(&disk->tracks[track_number][side], buffer + offset, available, extended))
            {
                return false;
            }

            for (int i = 0; i < disk->tracks[track_number][side].sector_count; i++)
            {
                if (disk->tracks[track_number][side].sectors[i].copies > 1)
                {
                    disk->has_weak_sectors = true;
                }
            }

            offset += size;
        }
    }

    disk->track_count = (uint8_t)tracks;
    disk->side_count = (uint8_t)sides;
    disk->extended = extended;

    return true;
}

static bool can_save_standard(const UPD_Disk* disk, uint32_t* track_size)
{
    uint32_t common = 0;

    if (disk->extended)
    {
        return false;
    }

    for (int track_number = 0; track_number < disk->track_count; track_number++)
    {
        for (int side = 0; side < disk->side_count; side++)
        {
            const UPD_Track* track = &disk->tracks[track_number][side];
            uint32_t total = 0;

            if (track->sector_count == 0)
            {
                return false;
            }

            for (int i = 0; i < track->sector_count; i++)
            {
                if (track->sectors[i].data_length != UPD_sector_bytes(track->sector_size_n))
                {
                    return false;
                }

                total += track->sectors[i].data_length;
            }

            total = 0x100 + ((total + 255) / 256) * 256;

            if (common && total != common)
            {
                return false;
            }

            common = total;
        }
    }

    if (common == 0 || common > 0xffff)
    {
        return false;
    }

    *track_size = common;
    return true;
}

// The size of each track in the extended format, with its header, or 0 if it has no sectors. Returns false if one is too big for it
static bool get_track_sizes(const UPD_Disk* disk, uint32_t track_size[UPD_MAX_TRACKS][UPD_MAX_SIDES])
{
    for (int track_number = 0; track_number < disk->track_count; track_number++)
    {
        for (int side = 0; side < disk->side_count; side++)
        {
            const UPD_Track* track = &disk->tracks[track_number][side];
            uint32_t total = 0;

            track_size[track_number][side] = 0;

            if (track->sector_count == 0)
            {
                continue;
            }

            for (int i = 0; i < track->sector_count; i++)
            {
                if (track->sectors[i].data_length > 0xffff)
                {
                    return false;
                }

                total += track->sectors[i].data_length;
            }

            track_size[track_number][side] = 0x100 + ((total + 255) / 256) * 256;

            if (track_size[track_number][side] > 0xff00)
            {
                return false;
            }
        }
    }

    return true;
}

static void write_image_header(uint8_t* header, const UPD_Disk* disk, uint32_t track_size[UPD_MAX_TRACKS][UPD_MAX_SIDES], bool standard,
    uint32_t standard_size)
{
    if (standard)
    {
        memcpy(header, "MV - CPCEMU Disk-File\r\nDisk-Info\r\n", 34);
        bytes_write16(header + 0x32, standard_size);
    }
    else
    {
        memcpy(header, "EXTENDED CPC DSK File\r\nDisk-Info\r\n", 34);

        for (int track_number = 0; track_number < disk->track_count; track_number++)
        {
            for (int side = 0; side < disk->side_count; side++)
            {
                header[0x34 + track_number * disk->side_count + side] = (uint8_t)(track_size[track_number][side] / 256);
            }
        }
    }

    memcpy(header + 0x22, "BadZX         ", 14);
    header[0x30] = disk->track_count;
    header[0x31] = disk->side_count;
}

static void write_image_track(uint8_t* block, const UPD_Track* track, int track_number, int side)
{
    memcpy(block, "Track-Info\r\n", 12);
    block[0x10] = (uint8_t)track_number;
    block[0x11] = (uint8_t)side;
    block[0x14] = track->sector_size_n;
    block[0x15] = track->sector_count;
    block[0x16] = track->gap3;
    block[0x17] = track->filler;

    uint8_t* data = block + 0x100;

    for (int i = 0; i < track->sector_count; i++)
    {
        const UPD_Sector* sector = &track->sectors[i];
        uint8_t* info = block + 0x18 + 8 * i;

        info[0] = sector->c;
        info[1] = sector->h;
        info[2] = sector->r;
        info[3] = sector->n;
        info[4] = sector->st1;
        info[5] = sector->st2;
        bytes_write16(info + 6, sector->data_length);
        memcpy(data, sector->data, sector->data_length);
        data += sector->data_length;
    }
}

void UPD_free_disk(UPD_Disk* disk)
{
    for (int track_number = 0; track_number < UPD_MAX_TRACKS; track_number++)
    {
        for (int side = 0; side < UPD_MAX_SIDES; side++)
        {
            free_track(&disk->tracks[track_number][side]);
        }
    }

    free(disk->path);
    free(disk);
}

UPD_Disk* UPD_read_dsk(const char* file_name)
{
    uint8_t* buffer;
    size_t length;
    if (File_read(file_name, UPD_MAX_FILE_SIZE, &buffer, &length) != FILE_READ_OK)
    {
        return NULL;
    }

    UPD_Disk* disk = (UPD_Disk*)calloc(1, sizeof(UPD_Disk));
    if (disk == NULL)
    {
        free(buffer);
        return NULL;
    }

    const bool ok = parse_dsk(disk, buffer, length);
    free(buffer);

    if (!ok)
    {
        UPD_free_disk(disk);
        return NULL;
    }

    disk->path = string_copy(file_name);
    return disk;
}

UPD_Disk* UPD_create_empty_disk(void)
{
    UPD_Disk* disk = calloc(1, sizeof(UPD_Disk));
    if (disk == NULL)
    {
        return NULL;
    }

    disk->track_count = EMPTY_DISK_TRACKS;
    disk->side_count = 1;

    for (int track_number = 0; track_number < EMPTY_DISK_TRACKS; track_number++)
    {
        UPD_Track* track = &disk->tracks[track_number][0];
        track->sector_size_n = EMPTY_DISK_SIZE_N;
        track->gap3 = EMPTY_DISK_GAP3;
        track->filler = EMPTY_DISK_FILLER;

        for (int i = 0; i < EMPTY_DISK_SECTORS; i++)
        {
            UPD_Sector* sector = &track->sectors[i];
            sector->c = (uint8_t)track_number;
            sector->r = (uint8_t)(i + 1);
            sector->n = EMPTY_DISK_SIZE_N;
            sector->size = UPD_sector_bytes(EMPTY_DISK_SIZE_N);
            sector->data_length = sector->size;
            sector->copies = 1;
            sector->data = malloc(sector->size);
            if (sector->data == NULL)
            {
                UPD_free_disk(disk);
                return NULL;
            }

            memset(sector->data, EMPTY_DISK_FILLER, sector->size);
            track->sector_count++;
        }
    }

    return disk;
}

bool UPD_write_dsk(UPD_Disk* disk, const char* file_name)
{
    uint32_t track_size[UPD_MAX_TRACKS][UPD_MAX_SIDES];
    uint32_t standard_size = 0;
    const bool standard = can_save_standard(disk, &standard_size);

    if (!get_track_sizes(disk, track_size))
    {
        return false;
    }

    size_t length = 0x100;
    for (int track_number = 0; track_number < disk->track_count; track_number++)
    {
        for (int side = 0; side < disk->side_count; side++)
        {
            length += track_size[track_number][side] == 0 ? 0 : standard ? standard_size : track_size[track_number][side];
        }
    }

    uint8_t* image = calloc(length, 1);
    if (image == NULL)
    {
        return false;
    }

    write_image_header(image, disk, track_size, standard, standard_size);

    uint8_t* block = image + 0x100;

    for (int track_number = 0; track_number < disk->track_count; track_number++)
    {
        for (int side = 0; side < disk->side_count; side++)
        {
            if (track_size[track_number][side] == 0)
            {
                continue;
            }

            write_image_track(block, &disk->tracks[track_number][side], track_number, side);
            block += standard ? standard_size : track_size[track_number][side];
        }
    }

    const bool ok = File_write(file_name, image, length) == FILE_WRITE_OK;
    free(image);

    // file_name can be the path of the disk
    char* path = ok ? string_copy(file_name) : NULL;
    if (path == NULL)
    {
        return false;
    }

    free(disk->path);
    disk->path = path;
    disk->modified = false;
    return true;
}
