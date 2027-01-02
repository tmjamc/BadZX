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
    bool is_save;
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
static bool is_saving = false; // The worker is doing a save

static int save_count = 0; // Only for the thread that adds the jobs, which is also the one that finishes them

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

        is_saving = job->is_save;
        Platform_unlock(&lock);
        job->work(job->data);
        Platform_lock(&lock);
        is_saving = false;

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

static void add_job(Job_Work work, Job_Done done, void* data, bool is_save)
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
    job->is_save = is_save;
    save_count += is_save;

    Platform_lock(&lock);
    push(&waiting, job);
    Platform_unlock(&lock);
    Platform_condition_signal(&job_waiting);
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
    const bool save_stuck = is_saving;
    Platform_unlock(&lock);

    // Also if the worker doesn't answer, but not if it's still saving: it can be the same file
    for (Job* job = left_waiting.first; job != NULL && !save_stuck; job = job->next)
    {
        if (job->is_save)
        {
            job->work(job->data);
        }
    }

    if (stopped)
    {
        drop_all(&left_waiting);
        drop_all(&left_finished);
    }
}

void Jobs_run(Job_Work work, Job_Done done, void* data)
{
    add_job(work, done, data, false);
}

void Jobs_run_save(Job_Work work, Job_Done done, void* data)
{
    add_job(work, done, data, true);
}

bool Jobs_is_saving(void)
{
    return save_count > 0;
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
        save_count -= job->is_save;
        job->done(job->data, true);
        free(job);
    }
}
