#pragma once

#include <stdint.h>

/**
 * @brief Convenience macro for initializing a Task structure.
 *
 * Initializes a task with the specified function, execution period,
 * priority, and context. The next execution time is set to zero.
 *
 * @param f   Task function pointer.
 * @param t   Task execution period in milliseconds.
 * @param p   Task priority.
 * @param ctx Pointer to task context.
 */
#define TASK_INIT(f, t, p, ctx) { f, t, p, 0, ctx }

/**
 * @brief Global system tick counter.
 *
 * Incremented by the SysTick interrupt handler every 1 millisecond.
 * Used by the scheduler to determine task execution timing.
 */
volatile uint32_t STICKS;

/**
 * @brief Task function prototype.
 *
 * All scheduled tasks must conform to this function signature.
 *
 * @param context Pointer to task-specific context data.
 */
typedef void (*task_func)(void* context);

/**
 * @brief Task priority classification.
 */
typedef enum {
    CRITICAL,      /**< Task executes with interrupts disabled */
    NON_CRITICAL,  /**< Task executes with interrupts enabled */
    IDLE           /**< Task executes only when no other task is ready */
} TaskType;

/**
 * @brief Task control block.
 *
 * Describes a scheduled task, including its execution timing,
 * priority, and associated context.
 */
typedef struct {
    task_func func;        /**< Task function pointer */
    uint32_t  task_time;   /**< Task execution period in milliseconds */
    TaskType  task_priority; /**< Task priority level */
    uint32_t  next_run;    /**< Next scheduled execution time (ticks) */
    void*     context;     /**< Pointer to task-specific context */
} Task;

/**
 * @brief Initialize the scheduler subsystem.
 *
 * Configures the system clock, SysTick timer, and enables
 * interrupts required for task scheduling.
 */
void Sinit(void);

/**
 * @brief Start the cooperative task scheduler.
 *
 * Enters the scheduler main loop and executes tasks according
 * to their timing and priority. This function does not return.
 *
 * @param tasks Pointer to an array of task pointers.
 * @param number_of_tasks Number of tasks in the array.
 */
void Srun(Task** tasks, uint8_t number_of_tasks);
