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

static void free_track(UPD_Track* t)
{
    for (int i = 0; i < t->sector_count; i++)
    {
        free(t->sectors[i].data);
        t->sectors[i].data = NULL;
    }

    t->sector_count = 0;
}

static bool parse_track(UPD_Track* tr, const uint8_t* b, size_t avail, bool extended)
{
    if (avail < 0x100 || memcmp(b, "Track-Info", 10) != 0)
    {
        return false;
    }

    const uint8_t count = b[0x15];
    if (count > UPD_MAX_SECTORS)
    {
        return false;
    }

    tr->sector_size_n = b[0x14];
    tr->gap3 = b[0x16];
    tr->filler = b[0x17];

    size_t pos = 0x100;

    for (int i = 0; i < count; i++)
    {
        const uint8_t* si = b + 0x18 + 8 * i;
        UPD_Sector* s = &tr->sectors[i];

        s->c = si[0];
        s->h = si[1];
        s->r = si[2];
        s->n = si[3];
        s->st1 = si[4];
        s->st2 = si[5];
        s->size = UPD_sector_bytes(s->n);

        const uint32_t actual = extended ? bytes_read16(si + 6) : UPD_sector_bytes(tr->sector_size_n);
        const uint32_t alloc = actual > s->size ? actual : s->size;

        s->data = (uint8_t*)calloc(alloc, 1);
        if (s->data == NULL)
        {
            return false;
        }

        tr->sector_count = (uint8_t)(i + 1);

        if (pos < avail)
        {
            const size_t available = avail - pos;
            memcpy(s->data, b + pos, actual < available ? actual : available);
        }

        pos += actual;
        s->data_length = actual;
        s->copies = (uint8_t)((actual >= 2u * s->size) ? (actual / s->size > 255 ? 255 : actual / s->size) : 1);
    }

    return true;
}

static bool parse_dsk(UPD_Disk* disk, const uint8_t* buf, size_t len)
{
    bool extended;

    if (len < 0x100)
    {
        return false;
    }

    if (memcmp(buf, "EXTENDED", 8) == 0)
    {
        extended = true;
    }
    else if (memcmp(buf, "MV - CPC", 8) == 0)
    {
        extended = false;
    }
    else
    {
        return false;
    }

    const int tracks = buf[0x30];
    const int sides = buf[0x31];

    if (tracks == 0 || tracks > UPD_MAX_TRACKS || sides == 0 || sides > UPD_MAX_SIDES)
    {
        return false;
    }

    const uint32_t standard_size = bytes_read16(buf + 0x32);

    if (!extended && standard_size < 0x100)
    {
        return false;
    }

    size_t offset = 0x100;

    for (int t = 0; t < tracks; t++)
    {
        for (int s = 0; s < sides; s++)
        {
            const uint32_t size = extended ? (uint32_t)buf[0x34 + t * sides + s] * 256 : standard_size;

            if (size == 0 || offset >= len)
            {
                continue;
            }

            const size_t avail = (len - offset) < size ? (len - offset) : size;

            if (!parse_track(&disk->tracks[t][s], buf + offset, avail, extended))
            {
                return false;
            }

            for (int i = 0; i < disk->tracks[t][s].sector_count; i++)
            {
                if (disk->tracks[t][s].sectors[i].copies > 1)
                {
                    disk->have_weak = true;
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

    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            const UPD_Track* tr = &disk->tracks[t][s];
            uint32_t total = 0;

            if (tr->sector_count == 0)
            {
                return false;
            }

            for (int i = 0; i < tr->sector_count; i++)
            {
                if (tr->sectors[i].data_length != UPD_sector_bytes(tr->sector_size_n))
                {
                    return false;
                }

                total += tr->sectors[i].data_length;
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
    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            const UPD_Track* tr = &disk->tracks[t][s];
            uint32_t total = 0;

            track_size[t][s] = 0;

            if (tr->sector_count == 0)
            {
                continue;
            }

            for (int i = 0; i < tr->sector_count; i++)
            {
                if (tr->sectors[i].data_length > 0xffff)
                {
                    return false;
                }

                total += tr->sectors[i].data_length;
            }

            track_size[t][s] = 0x100 + ((total + 255) / 256) * 256;

            if (track_size[t][s] > 0xff00)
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

        for (int t = 0; t < disk->track_count; t++)
        {
            for (int s = 0; s < disk->side_count; s++)
            {
                header[0x34 + t * disk->side_count + s] = (uint8_t)(track_size[t][s] / 256);
            }
        }
    }

    memcpy(header + 0x22, "BadZX         ", 14);
    header[0x30] = disk->track_count;
    header[0x31] = disk->side_count;
}

static void write_image_track(uint8_t* block, const UPD_Track* tr, int t, int s)
{
    memcpy(block, "Track-Info\r\n", 12);
    block[0x10] = (uint8_t)t;
    block[0x11] = (uint8_t)s;
    block[0x14] = tr->sector_size_n;
    block[0x15] = tr->sector_count;
    block[0x16] = tr->gap3;
    block[0x17] = tr->filler;

    uint8_t* data = block + 0x100;

    for (int i = 0; i < tr->sector_count; i++)
    {
        const UPD_Sector* sec = &tr->sectors[i];
        uint8_t* si = block + 0x18 + 8 * i;

        si[0] = sec->c;
        si[1] = sec->h;
        si[2] = sec->r;
        si[3] = sec->n;
        si[4] = sec->st1;
        si[5] = sec->st2;
        bytes_write16(si + 6, sec->data_length);
        memcpy(data, sec->data, sec->data_length);
        data += sec->data_length;
    }
}

void UPD_free_disk(UPD_Disk* disk)
{
    for (int t = 0; t < UPD_MAX_TRACKS; t++)
    {
        for (int s = 0; s < UPD_MAX_SIDES; s++)
        {
            free_track(&disk->tracks[t][s]);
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

    for (int t = 0; t < EMPTY_DISK_TRACKS; t++)
    {
        UPD_Track* track = &disk->tracks[t][0];
        track->sector_size_n = EMPTY_DISK_SIZE_N;
        track->gap3 = EMPTY_DISK_GAP3;
        track->filler = EMPTY_DISK_FILLER;

        for (int i = 0; i < EMPTY_DISK_SECTORS; i++)
        {
            UPD_Sector* sector = &track->sectors[i];
            sector->c = (uint8_t)t;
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
    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            length += track_size[t][s] == 0 ? 0 : standard ? standard_size : track_size[t][s];
        }
    }

    uint8_t* image = calloc(length, 1);
    if (image == NULL)
    {
        return false;
    }

    write_image_header(image, disk, track_size, standard, standard_size);

    uint8_t* block = image + 0x100;

    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            if (track_size[t][s] == 0)
            {
                continue;
            }

            write_image_track(block, &disk->tracks[t][s], t, s);
            block += standard ? standard_size : track_size[t][s];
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
