#include "jobs.h"

#include <stdlib.h>
#include <windows.h>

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

static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE job_waiting = CONDITION_VARIABLE_INIT;
static JobList waiting;
static JobList finished;
static bool stopping = false;

static HANDLE worker = NULL;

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

static DWORD WINAPI worker_run(void* param)
{
    (void)param;

    AcquireSRWLockExclusive(&lock);
    while (!stopping)
    {
        Job* job = pop(&waiting);
        if (job == NULL)
        {
            SleepConditionVariableSRW(&job_waiting, &lock, INFINITE, 0);
            continue;
        }

        ReleaseSRWLockExclusive(&lock);
        job->work(job->data);
        AcquireSRWLockExclusive(&lock);

        push(&finished, job);
    }
    ReleaseSRWLockExclusive(&lock);

    return 0;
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
    worker = CreateThread(NULL, 0, worker_run, NULL, 0, NULL);
    return worker != NULL;
}

void Jobs_clean_up(void)
{
    if (worker == NULL)
    {
        return;
    }

    AcquireSRWLockExclusive(&lock);
    stopping = true;
    ReleaseSRWLockExclusive(&lock);
    WakeConditionVariable(&job_waiting);

    const bool stopped = WaitForSingleObject(worker, STOP_WAIT_MS) == WAIT_OBJECT_0;
    CloseHandle(worker);
    worker = NULL;

    AcquireSRWLockExclusive(&lock);
    JobList left_waiting = waiting;
    JobList left_finished = finished;
    waiting = (JobList){ NULL, NULL };
    finished = (JobList){ NULL, NULL };
    ReleaseSRWLockExclusive(&lock);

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

    AcquireSRWLockExclusive(&lock);
    push(&waiting, job);
    ReleaseSRWLockExclusive(&lock);
    WakeConditionVariable(&job_waiting);
}

void Jobs_process_finished(void)
{
    AcquireSRWLockExclusive(&lock);
    JobList list = finished;
    finished = (JobList){ NULL, NULL };
    ReleaseSRWLockExclusive(&lock);

    Job* job;
    while ((job = pop(&list)) != NULL)
    {
        job->done(job->data, true);
        free(job);
    }
}
