#include "scheduler.h"

#include <stdbool.h>

#include <driverlib/interrupt.h>
#include <driverlib/sysctl.h>
#include <driverlib/systick.c>
#include <driverlib/timer.h>
#include <driverlib/watchdog.h>

/**
 * @brief Execute a single task with appropriate interrupt handling.
 *
 * This function handles interrupt masking for critical tasks
 * and invokes the task function with its context.
 *
 * @param task Pointer to the task to be executed.
 */
void SrunTask(Task *task);

/**
 * @brief System tick interrupt handler.
 *
 * Increments the global system tick counter used by the scheduler
 * for time-based task execution.
 */
void sys_ticks_int(void)
{
    STICKS += 1;
}

/**
 * @brief Initialize the scheduler timing infrastructure.
 *
 * Configures the system clock, SysTick timer, and enables
 * global interrupts. The SysTick interrupt provides a
 * 1 millisecond time base.
 */
void Sinit(void)
{
    /* Configure system clock:
     * - External 25 MHz crystal
     * - Main oscillator
     * - PLL enabled
     * - 480 MHz VCO
     * - Final system clock: 120 MHz
     */
    SysCtlClockFreqSet((SYSCTL_XTAL_25MHZ |
                        SYSCTL_OSC_MAIN |
                        SYSCTL_USE_PLL |
                        SYSCTL_CFG_VCO_480),
                        120000000);

    /* Configure SysTick for 1 ms interrupts */
    SysTickEnable();
    SysTickPeriodSet(120000);  /* 120 MHz / 120000 = 1 ms */
    SysTickIntRegister(sys_ticks_int);
    SysTickIntEnable();

    /* Enable global interrupts */
    IntMasterEnable();
}

/*
 * Optional watchdog initialization (currently disabled).
 *
 * Can be enabled to reset the system if the scheduler stalls.
 */
// void _setup_watch_dog(uint32_t timeout)
// {
//     SysCtlPeripheralEnable(SYSCTL_PERIPH_WDOG0);
//     while(!SysCtlPeripheralReady(SYSCTL_PERIPH_WDOG0));
//
//     WatchdogReloadSet(WATCHDOG0_BASE, timeout);
//     WatchdogEnable(WATCHDOG0_BASE);
//
//     IntMasterEnable();
// }

/**
 * @brief Start the cooperative scheduler.
 *
 * Iterates over the task list and executes tasks when their
 * scheduled execution time is reached. If no non-idle task
 * is ready, the idle task(s) are executed.
 *
 * This function does not return.
 *
 * @param tasks Pointer to an array of task pointers.
 * @param number_of_tasks Number of tasks in the array.
 */
void Srun(Task** tasks, uint8_t number_of_tasks)
{
    uint32_t timeout = SysCtlClockGet(); /* 1 second watchdog timeout */
    // _setup_watch_dog(timeout);

    while (1) {
        bool task_ran = false;
        int i;

        // WatchdogReloadSet(WATCHDOG0_BASE, timeout);

        /* Run all ready non-idle tasks */
        for (i = 0; i < number_of_tasks; i++) {
            if (STICKS >= tasks[i]->next_run &&
                tasks[i]->task_priority != IDLE) {

                SrunTask(tasks[i]);
                tasks[i]->next_run += tasks[i]->task_time;
                task_ran = true;
            }
        }

        /* If no task ran, execute idle task(s) */
        if (!task_ran) {
            for (i = 0; i < number_of_tasks; i++) {
                if (tasks[i]->task_priority == IDLE) {
                    SrunTask(tasks[i]);
                }
            }
        }
    }
}

/**
 * @brief Execute a task with priority-based interrupt control.
 *
 * Critical tasks are executed with global interrupts disabled
 * to ensure atomic execution.
 *
 * @param task Pointer to the task structure.
 */
void SrunTask(Task *task)
{
    if (task->task_priority == CRITICAL) {
        IntMasterDisable();
    }

    task->func(task->context);

    if (task->task_priority == CRITICAL) {
        IntMasterEnable();
    }
}
