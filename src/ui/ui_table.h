#ifndef UI_TABLE_H
#define UI_TABLE_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"
#include "ui_scrollbar.h"

#define UI_TABLE_COLUMN_ALIGN_RIGHT 0x0001
#define UI_TABLE_COLUMN_AUTO_WIDTH  0x0002
#define UI_TABLE_COLUMN_NO_TRIM     0x0004

typedef struct
{
    const char* title;
    float width;
    uint16_t flags;
} UI_TableColumn;

typedef struct
{
    int id;
    char** column_values;
    bool dimmed;
} UI_TableRow;

typedef struct
{
    float width;
    float height;
    uint16_t flags;
    int column_count;
    UI_TableColumn* columns;
    int row_count;
    UI_TableRow* rows;
    int selected_row_id;
    int selected_row_index;
    int row_clicked_count;
    UI_Scrollbar horizontal_scrollbar;
    UI_Scrollbar vertical_scrollbar;
    int hover_index;
    bool loading;
    bool default_focus;  // It receives the keys from the start
    bool keys_only_mark; // The arrows only mark a row, and SPACE or RETURN click it. The selected row is only shown with the focus
} UI_Table;

bool UI_table_render(const UI_Window* parent_window, UI_Table* table, float* x, float* y);
void UI_table_clean_up(UI_Table* table);
void UI_table_select_row(UI_Table* table, int row_id);
void UI_table_go_to_row(UI_Table* table, int row);

#endif
