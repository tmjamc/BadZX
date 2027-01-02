#include "folder_card.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sd_card.h"
#include "platform.h"
#include "paths.h"
#include "code_page.h"
#include "array.h"
#include "str.h"
#include "bytes.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ENTRIES_MAX                 200000 // Of the whole card. A disk of the PC chosen by mistake would take minutes

// The sectors of the card
#define PARTITION_SECTOR            8192
#define RESERVED_SECTORS            32
#define INFO_SECTOR                 1
#define BACKUP_BOOT_SECTOR          6
#define TABLE_COUNT                 2
#define SIZE_UNIT_SECTORS           1024 // The size of a card is a count of 512K

#define CLUSTER_SECTORS_MIN         8
#define CLUSTER_SECTORS_MAX         64
#define CLUSTERS_MIN                65536 // With less than 65525, it would be FAT16
#define CLUSTERS_COMFORTABLE        0x100000 // With more, the clusters are made bigger
#define CLUSTERS_MAX                0x0fff0000
#define FIRST_CLUSTER               2
#define CLUSTER_SIZE                4 // Bytes in the table
#define CLUSTERS_PER_SECTOR         (SD_CARD_SECTOR_SIZE / CLUSTER_SIZE)
#define CLUSTER_MEDIA               0x0ffffff8 // The first one of the table, which isn't used
#define CLUSTER_END                 0x0fffffff

#define PARTITION_TABLE             446
#define PARTITION_TYPE_FAT32_LBA    0x0c
#define MEDIA_FIXED_DISK            0xf8
#define SIGNATURE                   510

// The entry of a file in its folder
#define ENTRY_SIZE                  32
#define FOLDER_SIZE_MAX             (65535 * ENTRY_SIZE) // Without the one that ends it
#define ENTRY_ATTRIBUTES            11
#define ENTRY_CREATION_TIME         14
#define ENTRY_CREATION_DATE         16
#define ENTRY_ACCESS_DATE           18
#define ENTRY_CLUSTER_HIGH          20
#define ENTRY_TIME                  22
#define ENTRY_DATE                  24
#define ENTRY_CLUSTER_LOW           26
#define ENTRY_FILE_SIZE             28
#define ATTRIBUTE_LABEL             0x08
#define ATTRIBUTE_FOLDER            0x10
#define ATTRIBUTE_ARCHIVE           0x20
#define ATTRIBUTE_LONG_NAME         0x0f

#define BASE_SIZE                   8
#define SHORT_NAME_SIZE             11 // With the extension, without the dot
#define SHARED_BASE_SIZE            6 // What is kept of a long name, before the ~
#define LONG_NAME_MAX               255
#define LONG_NAME_PART              13 // Characters in each entry
#define LONG_NAME_LAST              0x40
#define LONG_NAME_CHECKSUM          13

// A file or a folder with data in the card. They are one after another, without fragments
typedef struct
{
    char* path;
    uint8_t* data; // Of a folder, its entries
    uint32_t size;
    uint32_t parent;
    uint32_t entry; // Position of its entry in the data of the parent
    uint32_t first_cluster;
    uint32_t cluster_count;
    bool folder;
} Item;

// A name found in the folder that is being read
typedef struct
{
    char* name;
    uint32_t size;
    time_t time;
    bool folder;
    bool has_short_name;
    bool needs_long_name;
    uint8_t short_name[SHORT_NAME_SIZE];
} Found;

typedef struct
{
    Found* names;
    size_t count;
    size_t capacity;
    size_t count_max;
    bool failed;
} FoundList;

// The short names used in a folder, to not repeat them. For the ones with a number, the next one to try is kept in the name with a 0
typedef struct
{
    uint8_t name[SHORT_NAME_SIZE];
    bool used;
    int next_number;
} ShortName;

static Item* items = NULL;
static size_t item_count;
static size_t item_capacity;
static size_t entry_count;
static uint32_t cluster_sectors;
static uint32_t cluster_count; // Of the partition
static uint32_t used_clusters;
static uint32_t table_sectors;
static uint32_t partition_sectors;
static FILE* open_file = NULL; // The last one read, as a file is usually read from its start to its end
static size_t open_item;
static bool is_file_in_use = false; // Read in this frame

static bool add_item(char* path, uint32_t size, bool folder, uint32_t parent, uint32_t entry)
{
    Item* new_items = path != NULL ? array_reserve(items, &item_capacity, item_count + 1, sizeof(Item)) : NULL;
    if (new_items == NULL)
    {
        free(path);
        return false;
    }

    items = new_items;
    items[item_count++] = (Item){ .path = path, .size = size, .folder = folder, .parent = parent, .entry = entry };
    return true;
}

#pragma region Names
static bool add_found(void* data, const char* name, bool folder, bool hidden, uint64_t size, time_t time)
{
    FoundList* list = data;
    if (hidden || (!folder && size > UINT32_MAX))
    {
        return true;
    }

    Found* names = list->count < list->count_max ? array_reserve(list->names, &list->capacity, list->count + 1, sizeof(Found)) : NULL;
    if (names == NULL)
    {
        list->failed = true;
        return false;
    }
    list->names = names;

    Found* found = &list->names[list->count];
    *found = (Found){ .name = string_copy(name), .size = folder ? 0 : (uint32_t)size, .time = time, .folder = folder };
    list->failed = found->name == NULL;
    list->count += found->name != NULL;
    return !list->failed;
}

static int compare_found(const void* a, const void* b)
{
    const char* name_a = ((const Found*)a)->name;
    const char* name_b = ((const Found*)b)->name;
    const int order = _stricmp(name_a, name_b);
    return order != 0 ? order : strcmp(name_a, name_b);
}

// Returns the character in upper case, or 0 if a short name can't have it
static uint8_t get_short_character(char c)
{
    if (c >= 'a' && c <= 'z')
    {
        return (uint8_t)(c - 'a' + 'A');
    }

    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c != '\0' && strchr("!#$%&'()-@^_`{}~", c) != NULL) ? (uint8_t)c : 0;
}

// Without the characters that it can't have, and cut. Returns true if it's the whole name, but for the case
static bool make_short_name(const char* name, uint8_t* short_name)
{
    const char* dot = strrchr(name, '.');
    if (dot == name)
    {
        dot = NULL;
    }

    memset(short_name, ' ', SHORT_NAME_SIZE);
    bool whole = dot == NULL || dot[1] != '\0';
    int length = 0;
    int end = BASE_SIZE;
    for (const char* c = name; *c != '\0'; c++)
    {
        if (c == dot)
        {
            length = BASE_SIZE;
            end = SHORT_NAME_SIZE;
            continue;
        }

        const uint8_t character = get_short_character(*c);
        if (character != 0 && length < end)
        {
            short_name[length++] = character;
        }
        else
        {
            whole = false;
        }
    }

    if (short_name[0] == ' ')
    {
        short_name[0] = '_';
        whole = false;
    }
    return whole;
}

static bool has_lower_case(const char* name)
{
    while (*name != '\0' && !(*name >= 'a' && *name <= 'z'))
    {
        name++;
    }
    return *name != '\0';
}

// Returns its place, or the free one where it has to go. The size of the table is a power of two, and there is always a free place
static ShortName* find_short_name(ShortName* table, size_t size, const uint8_t* name)
{
    uint32_t hash = 2166136261u;
    for (int i = 0; i < SHORT_NAME_SIZE; i++)
    {
        hash = (hash ^ name[i]) * 16777619u;
    }

    size_t i = hash & (size - 1);
    while (table[i].used && memcmp(table[i].name, name, SHORT_NAME_SIZE) != 0)
    {
        i = (i + 1) & (size - 1);
    }
    return &table[i];
}

static bool use_short_name(ShortName* place, const uint8_t* name)
{
    if (place->used)
    {
        return false;
    }

    memcpy(place->name, name, SHORT_NAME_SIZE);
    place->used = true;
    place->next_number = 1;
    return true;
}

static void put_number(uint8_t* short_name, int base_length, int number)
{
    char text[BASE_SIZE + 1];
    const int length = snprintf(text, sizeof(text), "~%d", number);
    const int position = min(base_length, BASE_SIZE - length);
    memset(short_name + position, ' ', (size_t)(BASE_SIZE - position));
    memcpy(short_name + position, text, (size_t)length);
}

// As Windows does: the names that fit in 8.3 stay, and the others have a ~ and a number
static bool make_short_names(FoundList* list)
{
    size_t size = 16;
    while (size < list->count * 4)
    {
        size *= 2;
    }

    ShortName* table = calloc(size, sizeof(ShortName));
    if (table == NULL)
    {
        return false;
    }

    for (size_t i = 0; i < list->count; i++)
    {
        Found* found = &list->names[i];
        found->has_short_name = make_short_name(found->name, found->short_name) && use_short_name(find_short_name(table, size, found->short_name), found->short_name);
        found->needs_long_name = !found->has_short_name || has_lower_case(found->name);
    }

    for (size_t i = 0; i < list->count; i++)
    {
        uint8_t* name = list->names[i].short_name;
        if (list->names[i].has_short_name)
        {
            continue;
        }

        int base_length = 0;
        while (base_length < SHARED_BASE_SIZE && name[base_length] != ' ')
        {
            base_length++;
        }

        uint8_t base[SHORT_NAME_SIZE];
        memcpy(base, name, SHORT_NAME_SIZE);
        put_number(name, base_length, 0);
        ShortName* numbers = find_short_name(table, size, name);
        use_short_name(numbers, name);

        do
        {
            memcpy(name, base, SHORT_NAME_SIZE);
            put_number(name, base_length, numbers->next_number++);
        }
        while (!use_short_name(find_short_name(table, size, name), name));
    }

    free(table);
    return true;
}

// In UTF-16. Returns its length, or 0 if it's too long
static int get_long_name(const char* name, uint16_t* long_name)
{
    int length = 0;
    while (*name != '\0')
    {
        uint32_t character;
        name += Code_page_read_utf8(name, &character);
        if (length + (character >= 0x10000 ? 2 : 1) > LONG_NAME_MAX)
        {
            return 0;
        }

        if (character >= 0x10000)
        {
            long_name[length++] = (uint16_t)(0xd800 + ((character - 0x10000) >> 10));
            long_name[length++] = (uint16_t)(0xdc00 + ((character - 0x10000) & 0x3ff));
        }
        else
        {
            // Linux and macOS have files with the characters that Windows forbids
            long_name[length++] = character < ' ' || (character < 0x80 && strchr("\"*/:<>?\\|", (int)character) != NULL) ? '_' : (uint16_t)character;
        }
    }

    return length;
}
#pragma endregion

#pragma region Folders
static void write_entry(uint8_t* entry, const uint8_t* short_name, uint8_t attributes, uint32_t size, time_t time)
{
    memcpy(entry, short_name, SHORT_NAME_SIZE);
    entry[ENTRY_ATTRIBUTES] = attributes;
    bytes_write32(entry + ENTRY_FILE_SIZE, size);

    uint16_t date = (1 << 5) | 1; // The first one: 1 January 1980
    uint16_t hour = 0;
    const struct tm* local = localtime(&time);
    if (local != NULL && local->tm_year >= 80 && local->tm_year < 80 + 128)
    {
        date = (uint16_t)(((local->tm_year - 80) << 9) | ((local->tm_mon + 1) << 5) | local->tm_mday);
        hour = (uint16_t)((local->tm_hour << 11) | (local->tm_min << 5) | (min(local->tm_sec, 59) / 2));
    }

    bytes_write16(entry + ENTRY_CREATION_TIME, hour);
    bytes_write16(entry + ENTRY_CREATION_DATE, date);
    bytes_write16(entry + ENTRY_ACCESS_DATE, date);
    bytes_write16(entry + ENTRY_TIME, hour);
    bytes_write16(entry + ENTRY_DATE, date);
}

static void write_entry_cluster(uint8_t* entry, uint32_t cluster)
{
    bytes_write16(entry + ENTRY_CLUSTER_HIGH, cluster >> 16);
    bytes_write16(entry + ENTRY_CLUSTER_LOW, cluster);
}

// The entries of a long name go before the one of the file, from the last part to the first
static uint8_t* write_long_name(uint8_t* entry, const uint16_t* long_name, int length, const uint8_t* short_name)
{
    static const uint8_t POSITIONS[LONG_NAME_PART] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

    uint8_t checksum = 0;
    for (int i = 0; i < SHORT_NAME_SIZE; i++)
    {
        checksum = (uint8_t)(((checksum & 1) << 7) + (checksum >> 1) + short_name[i]);
    }

    const int parts = (length + LONG_NAME_PART - 1) / LONG_NAME_PART;
    for (int part = parts; part > 0; part--)
    {
        entry[0] = (uint8_t)(part | (part == parts ? LONG_NAME_LAST : 0));
        entry[ENTRY_ATTRIBUTES] = ATTRIBUTE_LONG_NAME;
        entry[LONG_NAME_CHECKSUM] = checksum;
        for (int i = 0; i < LONG_NAME_PART; i++)
        {
            const int position = (part - 1) * LONG_NAME_PART + i;
            bytes_write16(entry + POSITIONS[i], position < length ? long_name[position] : position == length ? 0 : 0xffff);
        }
        entry += ENTRY_SIZE;
    }

    return entry;
}

// Makes the entries of the folder, and adds to the items what it has. The clusters aren't known yet
static bool write_folder(uint32_t index, const FoundList* list)
{
    size_t size = ENTRY_SIZE * 3; // The first ones, and the one that ends it
    for (size_t i = 0; i < list->count; i++)
    {
        size += ENTRY_SIZE * (1 + (list->names[i].needs_long_name ? strlen(list->names[i].name) / LONG_NAME_PART + 1 : 0));
    }

    uint8_t* data = calloc(size, 1);
    if (data == NULL)
    {
        return false;
    }
    items[index].data = data;

    uint8_t* entry = data;
    if (index == 0)
    {
        write_entry(entry, (const uint8_t*)"BADZX      ", ATTRIBUTE_LABEL, 0, 0);
        entry += ENTRY_SIZE;
    }
    else
    {
        write_entry(entry, (const uint8_t*)".          ", ATTRIBUTE_FOLDER, 0, 0);
        entry += ENTRY_SIZE;
        write_entry(entry, (const uint8_t*)"..         ", ATTRIBUTE_FOLDER, 0, 0);
        entry += ENTRY_SIZE;
    }

    for (size_t i = 0; i < list->count; i++)
    {
        const Found* found = &list->names[i];
        if (found->needs_long_name)
        {
            uint16_t long_name[LONG_NAME_MAX];
            const int length = get_long_name(found->name, long_name);
            if (length == 0)
            {
                continue;
            }
            entry = write_long_name(entry, long_name, length, found->short_name);
        }

        write_entry(entry, found->short_name, found->folder ? ATTRIBUTE_FOLDER : ATTRIBUTE_ARCHIVE, found->size, found->time);
        if ((found->folder || found->size > 0) && !add_item(Paths_join(items[index].path, found->name), found->size, found->folder, index, (uint32_t)(entry - data)))
        {
            return false;
        }
        entry += ENTRY_SIZE;
    }

    if (entry - data > FOLDER_SIZE_MAX)
    {
        return false;
    }
    items[index].size = (uint32_t)(entry - data) + ENTRY_SIZE;
    return true;
}

static bool read_folder(uint32_t index)
{
    FoundList list = { .count_max = ENTRIES_MAX - entry_count };
    Platform_list_folder(items[index].path, add_found, &list);
    entry_count += list.count;

    bool ok = !list.failed;
    if (ok && list.count > 0)
    {
        qsort(list.names, list.count, sizeof(Found), compare_found);
        ok = make_short_names(&list);
    }
    ok = ok && write_folder(index, &list);

    for (size_t i = 0; i < list.count; i++)
    {
        free(list.names[i].name);
    }
    free(list.names);
    return ok;
}
#pragma endregion

static uint64_t count_clusters(void)
{
    const uint32_t cluster_size = cluster_sectors * SD_CARD_SECTOR_SIZE;
    uint64_t count = 0;
    for (size_t i = 0; i < item_count; i++)
    {
        items[i].cluster_count = (uint32_t)(((uint64_t)items[i].size + cluster_size - 1) / cluster_size);
        count += items[i].cluster_count;
    }
    return count;
}

// Gives its clusters to each item, and writes them in the folders. Returns the sectors of the card, or 0 if it's too big
static uint32_t place_items(void)
{
    cluster_sectors = CLUSTER_SECTORS_MIN;
    uint64_t count = count_clusters();
    while (count > CLUSTERS_COMFORTABLE && cluster_sectors < CLUSTER_SECTORS_MAX)
    {
        cluster_sectors *= 2;
        count = count_clusters();
    }

    if (count > CLUSTERS_MAX)
    {
        return 0;
    }

    used_clusters = (uint32_t)count;
    cluster_count = max(used_clusters, CLUSTERS_MIN);
    table_sectors = (cluster_count + FIRST_CLUSTER + CLUSTERS_PER_SECTOR - 1) / CLUSTERS_PER_SECTOR;

    const uint64_t partition = RESERVED_SECTORS + (uint64_t)table_sectors * TABLE_COUNT + (uint64_t)cluster_count * cluster_sectors;
    const uint64_t sectors = (PARTITION_SECTOR + partition + SIZE_UNIT_SECTORS - 1) / SIZE_UNIT_SECTORS * SIZE_UNIT_SECTORS;
    if (sectors > UINT32_MAX)
    {
        return 0;
    }
    partition_sectors = (uint32_t)partition;

    uint32_t cluster = FIRST_CLUSTER;
    for (size_t i = 0; i < item_count; i++)
    {
        Item* item = &items[i];
        item->first_cluster = cluster;
        cluster += item->cluster_count;

        if (i > 0)
        {
            write_entry_cluster(items[item->parent].data + item->entry, item->first_cluster);
        }

        // In the .. of the folders of the root, it's 0. The parent always goes before
        if (i > 0 && item->folder)
        {
            write_entry_cluster(item->data, item->first_cluster);
            write_entry_cluster(item->data + ENTRY_SIZE, item->parent == 0 ? 0 : items[item->parent].first_cluster);
        }
    }

    return (uint32_t)sectors;
}

static void close_open_file(void)
{
    if (open_file != NULL)
    {
        fclose(open_file);
        open_file = NULL;
    }
}

uint32_t Folder_card_open(const char* path)
{
    Folder_card_close();

    // The items grow while the folders are read, each one after its parent
    bool ok = add_item(string_copy(path), 0, true, 0, 0);
    for (uint32_t i = 0; ok && i < item_count; i++)
    {
        ok = !items[i].folder || read_folder(i);
    }

    const uint32_t sectors = ok ? place_items() : 0;
    if (sectors == 0)
    {
        Folder_card_close();
    }
    return sectors;
}

void Folder_card_end_frame(void)
{
    if (!is_file_in_use)
    {
        close_open_file();
    }
    is_file_in_use = false;
}

void Folder_card_close(void)
{
    close_open_file();
    for (size_t i = 0; i < item_count; i++)
    {
        free(items[i].path);
        free(items[i].data);
    }
    free(items);
    items = NULL;
    item_count = 0;
    item_capacity = 0;
    entry_count = 0;
}

#pragma region Sectors
static void write_partition_table(uint8_t* data)
{
    uint8_t* partition = data + PARTITION_TABLE;
    memcpy(partition + 1, "\xfe\xff\xff", 3); // The old positions, by heads and tracks, aren't used
    partition[4] = PARTITION_TYPE_FAT32_LBA;
    memcpy(partition + 5, "\xfe\xff\xff", 3);
    bytes_write32(partition + 8, PARTITION_SECTOR);
    bytes_write32(partition + 12, partition_sectors);
    bytes_write16(data + SIGNATURE, 0xaa55);
}

static void write_boot_sector(uint8_t* data)
{
    memcpy(data, "\xeb\x58\x90MSDOS5.0", 11);
    bytes_write16(data + 11, SD_CARD_SECTOR_SIZE);
    data[13] = (uint8_t)cluster_sectors;
    bytes_write16(data + 14, RESERVED_SECTORS);
    data[16] = TABLE_COUNT;
    data[21] = MEDIA_FIXED_DISK;
    bytes_write16(data + 24, 63); // Sectors and heads
    bytes_write16(data + 26, 255);
    bytes_write32(data + 28, PARTITION_SECTOR);
    bytes_write32(data + 32, partition_sectors);
    bytes_write32(data + 36, table_sectors);
    bytes_write32(data + 44, FIRST_CLUSTER); // The root
    bytes_write16(data + 48, INFO_SECTOR);
    bytes_write16(data + 50, BACKUP_BOOT_SECTOR);
    data[64] = 0x80; // A hard disk
    data[66] = 0x29; // With these three
    bytes_write32(data + 67, 0x425a5858);
    memcpy(data + 71, "BADZX      ", 11);
    memcpy(data + 82, "FAT32   ", 8);
    bytes_write16(data + SIGNATURE, 0xaa55);
}

static void write_info_sector(uint8_t* data)
{
    bytes_write32(data, 0x41615252);
    bytes_write32(data + 484, 0x61417272);
    bytes_write32(data + 488, cluster_count - used_clusters);
    bytes_write32(data + 492, 0xffffffff); // The next free one isn't known
    bytes_write16(data + SIGNATURE, 0xaa55);
}

// The item of a cluster in use
static size_t find_item(uint32_t cluster)
{
    size_t first = 0;
    size_t last = item_count - 1;
    while (first < last)
    {
        const size_t middle = (first + last + 1) / 2;
        if (items[middle].first_cluster <= cluster)
        {
            first = middle;
        }
        else
        {
            last = middle - 1;
        }
    }
    return first;
}

static uint32_t get_next_cluster(uint32_t cluster)
{
    if (cluster < FIRST_CLUSTER)
    {
        return cluster == 0 ? CLUSTER_MEDIA : CLUSTER_END;
    }

    if (cluster >= FIRST_CLUSTER + used_clusters)
    {
        return 0;
    }

    const Item* item = &items[find_item(cluster)];
    return cluster == item->first_cluster + item->cluster_count - 1 ? CLUSTER_END : cluster + 1;
}

static bool read_item(size_t index, uint64_t position, uint8_t* data)
{
    const Item* item = &items[index];
    if (position >= item->size)
    {
        return true; // The end of its last cluster
    }

    const size_t length = (size_t)min(item->size - position, SD_CARD_SECTOR_SIZE);
    if (item->folder)
    {
        memcpy(data, item->data + position, length);
        return true;
    }

    if (open_file == NULL || open_item != index)
    {
        close_open_file();
        open_file = Platform_open_file(item->path, "rb");
        open_item = index;
    }
    is_file_in_use = true;
    return open_file != NULL && Platform_seek_file(open_file, (int64_t)position) && fread(data, 1, length, open_file) == length;
}

bool Folder_card_read_sector(uint32_t sector, uint8_t* data)
{
    memset(data, 0, SD_CARD_SECTOR_SIZE);
    if (sector == 0)
    {
        write_partition_table(data);
        return true;
    }

    if (sector < PARTITION_SECTOR || sector - PARTITION_SECTOR >= partition_sectors)
    {
        return true;
    }

    sector -= PARTITION_SECTOR;
    if (sector < RESERVED_SECTORS)
    {
        if (sector == 0 || sector == BACKUP_BOOT_SECTOR)
        {
            write_boot_sector(data);
        }
        else if (sector == INFO_SECTOR || sector == BACKUP_BOOT_SECTOR + INFO_SECTOR)
        {
            write_info_sector(data);
        }
        return true;
    }

    sector -= RESERVED_SECTORS;
    if (sector < table_sectors * TABLE_COUNT)
    {
        const uint32_t cluster = sector % table_sectors * CLUSTERS_PER_SECTOR;
        for (uint32_t i = 0; i < CLUSTERS_PER_SECTOR; i++)
        {
            bytes_write32(data + i * CLUSTER_SIZE, get_next_cluster(cluster + i));
        }
        return true;
    }

    sector -= table_sectors * TABLE_COUNT;
    const uint32_t cluster = FIRST_CLUSTER + sector / cluster_sectors;
    if (cluster >= FIRST_CLUSTER + used_clusters)
    {
        return true;
    }

    const size_t index = find_item(cluster);
    const uint64_t item_sector = (uint64_t)(cluster - items[index].first_cluster) * cluster_sectors + sector % cluster_sectors;
    return read_item(index, item_sector * SD_CARD_SECTOR_SIZE, data);
}
#pragma endregion
