#ifndef SCHED_H
#define SCHED_H

#include <stdint.h>

typedef struct task {
    uint32_t esp;
    uint32_t stack_base;
    int state; // 1 = ready/running, 0 = dead (never reclaimed in this phase)
    struct task *next;
    char name[16];
} task_t;

// Turns the currently-executing context (whatever called this) into "the
// main task" - task 0 in the round-robin ring. Must be called once, before
// any task_create()/yield() call.
void sched_init(void);

// Allocates a TASK_STACK_SIZE stack from the heap, builds an initial frame
// so switch_to lands on entry() the first time this task runs, and links it
// into the round-robin ring. Returns NULL if MAX_TASKS is already reached.
task_t* task_create(const char *name, void (*entry)(void));

// Cooperatively switches to the next task in the ring (round-robin). A
// no-op if this is the only task. Safe to call from ordinary code or from
// inside the timer IRQ handler - see kernel/switch.asm's comment for why.
void yield(void);

// Number of tasks currently in the ring (including main).
int sched_task_count(void);

const char* sched_current_task_name(void);

// Writes up to max task names/states (parallel arrays) starting from the
// current task, walking the ring. Returns the true task count (may exceed
// max). states_out entries mirror task_t.state (1 = ready/running).
int sched_list_tasks(const char **names_out, int *states_out, int max);

#endif
