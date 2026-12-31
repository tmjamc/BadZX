#ifndef JOBS_H
#define JOBS_H

#include <stdbool.h>

typedef void (*Job_Work)(void* data);

typedef void (*Job_Done)(void* data, bool completed);

bool Jobs_init(void);
void Jobs_clean_up(void); // Does the saves that are waiting, and drops the rest
void Jobs_run(Job_Work work, Job_Done done, void* data);
void Jobs_run_save(Job_Work work, Job_Done done, void* data); // For the files that the user saves: also done if the emulator closes before
bool Jobs_is_saving(void); // Until the done of every save has been called
void Jobs_process_finished(void);

#endif
