#ifndef MINISH_JOBS_H
#define MINISH_JOBS_H

#include <sys/types.h>

typedef enum {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE
} JobState;

typedef struct Job {
    int id;
    pid_t pgid;
    pid_t *pids;     /* every process in the pipeline */
    int npids;
    int remaining;   /* processes not yet exited */
    int stopped;     /* processes currently stopped */
    int last_status; /* exit status of the last pipeline stage */
    int last_stage_done;
    JobState state;
    char *cmdline;   /* original line, for `jobs` output */
    struct Job *next;
} Job;

/* Register a freshly launched pipeline. Returns the new job. */
Job *jobs_add(pid_t pgid, const pid_t *pids, int npids, const char *cmdline);

Job *jobs_find(int id);
Job *jobs_most_recent(void); /* highest-id job that is not done */

/* Remove a job from the table and free it. */
void jobs_remove(Job *job);

/*
 * Non-blocking sweep: reap any children that exited or stopped,
 * update job states, and print "[id] Done/Stopped ..." notifications
 * for background jobs. Done jobs are removed after notification.
 * Called before each prompt so the shell never leaves zombies.
 */
void jobs_reap_notify(void);

/* Print the job table (the `jobs` builtin). */
void jobs_print(void);

/*
 * Wait for a foreground job until every process exits or the job stops.
 * Returns the pipeline exit status (128 + signal if killed/stopped).
 * If the job finished it is removed from the table; if it stopped it
 * stays, marked JOB_STOPPED. `interactive` enables tcsetpgrp handoff.
 */
int jobs_wait_foreground(Job *job, int interactive);

#endif /* MINISH_JOBS_H */
