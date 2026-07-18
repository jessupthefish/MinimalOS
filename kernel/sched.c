#include <stddef.h>
#include "sched.h"
#include "../mm/pmm.h"
#include "../lib/string.h"

#define MAX_TASKS 8
#define TASK_STACK_SIZE 16384

extern void switch_to(uint32_t *old_esp_ptr, uint32_t new_esp);

static task_t tasks[MAX_TASKS];
static int num_tasks = 0;
static task_t *current_task = NULL;

void sched_init(void) {
    task_t *main_task = &tasks[0];
    num_tasks = 1;
    main_task->esp = 0; // unused until the first switch away from main
    main_task->stack_base = 0; // main runs on the stack the bootloader set up,
                                // not a heap-allocated one - nothing to free
    main_task->state = 1;
    main_task->next = main_task;
    strncpy(main_task->name, "main", sizeof(main_task->name));
    current_task = main_task;
}

task_t* task_create(const char *name, void (*entry)(void)) {
    if (num_tasks >= MAX_TASKS) {
        return NULL;
    }

    task_t *t = &tasks[num_tasks++];
    strncpy(t->name, name, sizeof(t->name) - 1);
    t->name[sizeof(t->name) - 1] = '\0';
    t->state = 1;

    uint8_t *stack = (uint8_t*)malloc(TASK_STACK_SIZE);
    t->stack_base = (uint32_t)stack;

    uint32_t *sp = (uint32_t*)(stack + TASK_STACK_SIZE);
    // Build a frame matching switch_to's pop sequence (ebp, edi, esi, ebx)
    // plus a "return address" of entry() on top, so the first switch_to
    // into this task pops four placeholder registers and then `ret`s
    // straight into entry() instead of back into whoever called switch_to.
    *(--sp) = (uint32_t)entry;
    *(--sp) = 0; // ebp
    *(--sp) = 0; // edi
    *(--sp) = 0; // esi
    *(--sp) = 0; // ebx
    t->esp = (uint32_t)sp;

    // Insert into the circular ring right after current_task.
    t->next = current_task->next;
    current_task->next = t;

    return t;
}

void yield(void) {
    task_t *prev = current_task;
    task_t *next = prev->next;
    if (next == prev) {
        return; // only one task in the ring - nothing to switch to
    }
    current_task = next;
    switch_to(&prev->esp, next->esp);
}

int sched_task_count(void) {
    return num_tasks;
}

const char* sched_current_task_name(void) {
    return current_task->name;
}

// Walks the ring starting from current_task, writing each name/state into
// the caller's arrays (capped at max). Returns the number of tasks found
// (may exceed max if the ring is larger than the caller's buffer).
int sched_list_tasks(const char **names_out, int *states_out, int max) {
    int count = 0;
    task_t *t = current_task;
    do {
        if (count < max) {
            names_out[count] = t->name;
            states_out[count] = t->state;
        }
        count++;
        t = t->next;
    } while (t != current_task);
    return count;
}
