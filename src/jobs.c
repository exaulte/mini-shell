#define _POSIX_C_SOURCE 200809L

#include "jobs.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static Job *jobs_head = NULL;
static int next_job_id = 1;

Job *jobs_add(pid_t pgid, const pid_t *pids, int npids, const char *cmdline)
{
    Job *job = calloc(1, sizeof *job);
    if (!job)
        return NULL;
    job->pids = malloc((size_t)npids * sizeof *job->pids);
    job->cmdline = strdup(cmdline ? cmdline : "");
    if (!job->pids || !job->cmdline) {
        free(job->pids);
        free(job->cmdline);
        free(job);
        return NULL;
    }
    memcpy(job->pids, pids, (size_t)npids * sizeof *job->pids);
    job->id = next_job_id++;
    job->pgid = pgid;
    job->npids = npids;
    job->remaining = npids;
    job->state = JOB_RUNNING;
    job->next = jobs_head;
    jobs_head = job;
    return job;
}

Job *jobs_find(int id)
{
    for (Job *j = jobs_head; j; j = j->next) {
        if (j->id == id)
            return j;
    }
    return NULL;
}

Job *jobs_most_recent(void)
{
    Job *best = NULL;
    for (Job *j = jobs_head; j; j = j->next) {
        if (j->state != JOB_DONE && (!best || j->id > best->id))
            best = j;
    }
    return best;
}

void jobs_remove(Job *job)
{
    Job **pp = &jobs_head;
    while (*pp && *pp != job)
        pp = &(*pp)->next;
    if (*pp)
        *pp = job->next;
    free(job->pids);
    free(job->cmdline);
    free(job);
}

static Job *job_of_pid(pid_t pid)
{
    for (Job *j = jobs_head; j; j = j->next) {
        for (int i = 0; i < j->npids; i++) {
            if (j->pids[i] == pid)
                return j;
        }
    }
    return NULL;
}

static int status_of(int wait_status)
{
    if (WIFEXITED(wait_status))
        return WEXITSTATUS(wait_status);
    if (WIFSIGNALED(wait_status))
        return 128 + WTERMSIG(wait_status);
    if (WIFSTOPPED(wait_status))
        return 128 + WSTOPSIG(wait_status);
    return 1;
}

/* Fold one waitpid() result into the job table. */
static void job_note(Job *job, pid_t pid, int wait_status)
{
    if (WIFSTOPPED(wait_status)) {
        job->stopped++;
        if (job->stopped >= job->remaining)
            job->state = JOB_STOPPED;
        job->last_status = status_of(wait_status);
        return;
    }
    if (WIFCONTINUED(wait_status)) {
        if (job->stopped > 0)
            job->stopped--;
        job->state = JOB_RUNNING;
        return;
    }
    /* Exited or killed. */
    if (job->remaining > 0)
        job->remaining--;
    if (job->stopped > 0)
        job->stopped--;
    /* Pipeline status comes from the last stage, whenever it finishes. */
    if (job->npids > 0 && pid == job->pids[job->npids - 1]) {
        job->last_status = status_of(wait_status);
        job->last_stage_done = 1;
    } else if (job->remaining == 0 && !job->last_stage_done) {
        job->last_status = status_of(wait_status);
    }
    if (job->remaining == 0)
        job->state = JOB_DONE;
    else if (job->stopped >= job->remaining)
        job->state = JOB_STOPPED;
}

void jobs_reap_notify(void)
{
    for (;;) {
        int ws;
        pid_t pid = waitpid(-1, &ws, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid <= 0)
            break;
        Job *job = job_of_pid(pid);
        if (job)
            job_note(job, pid, ws);
    }
    /* Notify + drop finished jobs; report newly stopped ones once. */
    Job *j = jobs_head;
    while (j) {
        Job *next = j->next;
        if (j->state == JOB_DONE) {
            printf("[%d] Done\t%s\n", j->id, j->cmdline);
            fflush(stdout);
            jobs_remove(j);
        }
        j = next;
    }
}

void jobs_print(void)
{
    jobs_reap_notify();
    /* Oldest first for readability: collect then reverse-print. */
    int count = 0;
    for (Job *j = jobs_head; j; j = j->next)
        count++;
    Job **arr = malloc((size_t)(count ? count : 1) * sizeof *arr);
    if (!arr)
        return;
    int i = 0;
    for (Job *j = jobs_head; j; j = j->next)
        arr[i++] = j;
    for (i = count - 1; i >= 0; i--) {
        const char *state = arr[i]->state == JOB_RUNNING  ? "Running"
                            : arr[i]->state == JOB_STOPPED ? "Stopped"
                                                           : "Done";
        printf("[%d] %s\t%s\n", arr[i]->id, state, arr[i]->cmdline);
    }
    free(arr);
    fflush(stdout);
}

int jobs_wait_foreground(Job *job, int interactive)
{
    if (interactive)
        tcsetpgrp(STDIN_FILENO, job->pgid);

    while (job->remaining > 0 && job->state != JOB_STOPPED) {
        int ws;
        pid_t pid = waitpid(-job->pgid, &ws, WUNTRACED | WCONTINUED);
        if (pid < 0) {
            if (errno == EINTR) {
                /* A background child may have changed state; sweep it so
                 * it doesn't zombie, then keep waiting on our job. */
                int bws;
                pid_t bpid;
                while ((bpid = waitpid(-1, &bws,
                                       WNOHANG | WUNTRACED | WCONTINUED)) > 0) {
                    Job *other = job_of_pid(bpid);
                    if (other && other != job)
                        job_note(other, bpid, bws);
                    else if (other == job)
                        job_note(job, bpid, bws);
                }
                continue;
            }
            break; /* ECHILD: nothing left to wait for */
        }
        job_note(job, pid, ws);
    }

    if (interactive)
        tcsetpgrp(STDIN_FILENO, getpgrp());

    int status = job->last_status;
    if (job->state == JOB_STOPPED) {
        printf("[%d] Stopped\t%s\n", job->id, job->cmdline);
        fflush(stdout);
    } else {
        jobs_remove(job);
    }
    return status;
}
