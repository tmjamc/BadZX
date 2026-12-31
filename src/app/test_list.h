#ifndef TEST_LIST_H
#define TEST_LIST_H

#include <stdbool.h>
#include <stdio.h>
#include "models.h"
#include "paths.h"

// The lists of programs of the PGO training and of the test runner. Each line is "model | frames | file | options", with the
// separator of Windows in the file, which is relative to a folder. Empty lines and lines starting with # are ignored

#define TEST_LIST_LINE_SIZE 2048

typedef struct
{
    const char* name;
    Model_Id id;
    int tape_resource_id;           // Its LOAD "" snapshot
} Test_ListModel;

typedef struct
{
    FILE* file;
    const char* folder;
    int line_number;
    char line[TEST_LIST_LINE_SIZE];
} Test_List;

typedef struct
{
    const Test_ListModel* model;    // NULL if the line isn't valid
    int frames;
    char path[PATHS_SIZE];
    char* options;                  // Empty if there are none. In the line of the list, until the next one is read
} Test_ListEntry;

bool Test_list_open(Test_List* list, const char* file_name, const char* folder);
void Test_list_close(Test_List* list);

// Returns false at the end of the list
bool Test_list_read(Test_List* list, Test_ListEntry* entry);

// A tape, which starts to load with the snapshot of the model, or a snapshot
bool Test_list_load_file(const Test_ListModel* model, const char* path);
bool Test_list_load_snapshot(const char* path);

#endif
