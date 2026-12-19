#ifndef JOBS_H
#define JOBS_H

#include <stdbool.h>

typedef void (*Job_Work)(void* data);

typedef void (*Job_Done)(void* data, bool completed);

bool Jobs_init(void);
void Jobs_clean_up(void);
void Jobs_run(Job_Work work, Job_Done done, void* data);
void Jobs_process_finished(void);

#endif
