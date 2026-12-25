#include "jobs.h"

#include <stdlib.h>
#include "platform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define STOP_WAIT_MS    2000

typedef struct Job
{
    Job_Work work;
    Job_Done done;
    void* data;
    struct Job* next;
} Job;

typedef struct
{
    Job* first;
    Job* last;
} JobList;

static Platform_Lock lock = PLATFORM_LOCK_INIT;
static Platform_Condition job_waiting = PLATFORM_CONDITION_INIT;
static JobList waiting;
static JobList finished;
static bool stopping = false;

static Platform_Thread* worker = NULL;

static void push(JobList* list, Job* job)
{
    job->next = NULL;
    if (list->last != NULL)
    {
        list->last->next = job;
    }
    else
    {
        list->first = job;
    }
    list->last = job;
}

static Job* pop(JobList* list)
{
    Job* job = list->first;
    if (job != NULL)
    {
        list->first = job->next;
        if (list->first == NULL)
        {
            list->last = NULL;
        }
    }
    return job;
}

static void worker_run(void* data)
{
    (void)data;

    Platform_lock(&lock);
    while (!stopping)
    {
        Job* job = pop(&waiting);
        if (job == NULL)
        {
            Platform_condition_wait(&job_waiting, &lock);
            continue;
        }

        Platform_unlock(&lock);
        job->work(job->data);
        Platform_lock(&lock);

        push(&finished, job);
    }
    Platform_unlock(&lock);
}

static void drop_all(JobList* list)
{
    Job* job;
    while ((job = pop(list)) != NULL)
    {
        job->done(job->data, false);
        free(job);
    }
}

bool Jobs_init(void)
{
    stopping = false;
    worker = Platform_thread_start(worker_run, NULL);
    return worker != NULL;
}

void Jobs_clean_up(void)
{
    if (worker == NULL)
    {
        return;
    }

    Platform_lock(&lock);
    stopping = true;
    Platform_unlock(&lock);
    Platform_condition_signal(&job_waiting);

    const bool stopped = Platform_thread_wait(worker, STOP_WAIT_MS);
    worker = NULL;

    Platform_lock(&lock);
    JobList left_waiting = waiting;
    JobList left_finished = finished;
    waiting = (JobList){ NULL, NULL };
    finished = (JobList){ NULL, NULL };
    Platform_unlock(&lock);

    if (stopped)
    {
        drop_all(&left_waiting);
        drop_all(&left_finished);
    }
}

void Jobs_run(Job_Work work, Job_Done done, void* data)
{
    Job* job = malloc(sizeof(Job));

    if (job == NULL || worker == NULL)
    {
        free(job);
        work(data);
        done(data, true);
        return;
    }

    job->work = work;
    job->done = done;
    job->data = data;

    Platform_lock(&lock);
    push(&waiting, job);
    Platform_unlock(&lock);
    Platform_condition_signal(&job_waiting);
}

void Jobs_process_finished(void)
{
    Platform_lock(&lock);
    JobList list = finished;
    finished = (JobList){ NULL, NULL };
    Platform_unlock(&lock);

    Job* job;
    while ((job = pop(&list)) != NULL)
    {
        job->done(job->data, true);
        free(job);
    }
}
