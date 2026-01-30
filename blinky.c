#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "inc/hw_memmap.h"
#include "driverlib/debug.h"
#include "driverlib/gpio.h"
#include "driverlib/sysctl.h"
#include "scheduler/scheduler.h"

#ifdef DEBUG
/**
 * @brief Error handler used when driverlib assertions fail.
 *
 * This function is called by the driver library when an internal
 * assertion fails. Execution halts in an infinite loop to allow
 * debugging.
 *
 * @param pcFilename Pointer to the source file name where the error occurred.
 * @param ui32Line   Line number where the error occurred.
 */
void __error__(char *pcFilename, uint32_t ui32Line)
{
    while(1);
}
#endif

/** Button bit masks corresponding to GPIO pins */
#define BUTTON1_MASK GPIO_PIN_0  /**< Push button 1 mask */
#define BUTTON2_MASK GPIO_PIN_1  /**< Push button 2 mask */

/**
 * @brief Logical button state derived from raw GPIO input.
 */
typedef enum {
    BUTTON_1,  /**< Only button 1 pressed */
    BUTTON_2,  /**< Only button 2 pressed */
    BOTH,      /**< Both buttons pressed */
    NONE       /**< No buttons pressed */
} State;

/**
 * @brief Shared task context passed to scheduler tasks.
 *
 * Contains pointers to shared application state so tasks
 * can communicate without global variables.
 */
typedef struct {
    int32_t* button_value;  /**< Raw GPIO button value */
    State*   button_state;  /**< Decoded logical button state */
    uint8_t* led_state;     /**< LED output state */
} TaskContext;

/* Task wrapper prototypes */
void read_push_buttons_task(void* ctx);
void publish_led_state_task(void* ctx);
void hardware_task(void* ctx);

/* Application logic prototypes */
void publish_led_state(State* button_state, uint8_t* led_state);
void read_push_buttons(int32_t* button_value, State* button_state);
void hardware(int32_t* buttons, uint8_t* leds);

void task_0(void* ctx);

/**
 * @brief Application entry point.
 *
 * Initializes hardware peripherals, configures GPIO,
 * creates tasks, and starts the scheduler.
 *
 * @return This function never returns.
 */
int main(void)
{
    /* Enable and wait for GPIO peripherals */
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPION);
    while(!SysCtlPeripheralReady(SYSCTL_PERIPH_GPION));

    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOF);
    while(!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOF));

    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOJ);
    while(!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOJ));

    /* Configure LED output pins */
    GPIOPinTypeGPIOOutput(GPIO_PORTN_BASE, GPIO_PIN_0 | GPIO_PIN_1);
    GPIOPinTypeGPIOOutput(GPIO_PORTF_BASE, GPIO_PIN_4);

    /* Turn on LEDs briefly at startup */
    GPIOPinWrite(GPIO_PORTN_BASE, GPIO_PIN_0, GPIO_PIN_0);
    GPIOPinWrite(GPIO_PORTN_BASE, GPIO_PIN_1, GPIO_PIN_1);

    /* Configure push buttons as inputs with pull-up resistors */
    GPIOPinTypeGPIOInput(GPIO_PORTJ_BASE, GPIO_PIN_0 | GPIO_PIN_1);
    GPIOPadConfigSet(GPIO_PORTJ_BASE,
                     GPIO_PIN_0 | GPIO_PIN_1,
                     GPIO_STRENGTH_8MA,
                     GPIO_PIN_TYPE_STD_WPU);

    /* Shared context values */
    int32_t button_value = 0;
    State   button_state = NONE;
    uint8_t led_state    = 0;

    /* Populate task context */
    TaskContext ctx = { &button_value, &button_state, &led_state };

    /* Task definitions */
    Task task0     = { task_0,                  10,  NON_CRITICAL, 0, NULL };
    Task task1     = { read_push_buttons_task,  20,  CRITICAL,     0, &ctx };
    Task task2     = { publish_led_state_task,  100, CRITICAL,     0, &ctx };
    Task idle_task = { hardware_task,            10,  IDLE,        0, &ctx };

    /* Task list */
    Task* tasks[] = { &task0, &task1, &task2, &idle_task };
    const size_t NUMBER_OF_TASKS = sizeof(tasks) / sizeof(tasks[0]);

    /* Initialize and start scheduler */
    Sinit();
    Srun(tasks, NUMBER_OF_TASKS);
}

/**
 * @brief Scheduler wrapper for button reading task.
 *
 * @param ctx Pointer to TaskContext structure.
 */
void read_push_buttons_task(void* ctx)
{
    TaskContext* context = (TaskContext*)ctx;
    read_push_buttons(context->button_value, context->button_state);
}

/**
 * @brief Scheduler wrapper for LED state publishing task.
 *
 * @param ctx Pointer to TaskContext structure.
 */
void publish_led_state_task(void* ctx)
{
    TaskContext* context = (TaskContext*)ctx;
    publish_led_state(context->button_state, context->led_state);
}

/**
 * @brief Scheduler wrapper for hardware I/O task.
 *
 * @param ctx Pointer to TaskContext structure.
 */
void hardware_task(void* ctx)
{
    TaskContext* context = (TaskContext*)ctx;
    hardware(context->button_value, context->led_state);
}

/**
 * @brief Decode raw button input into a logical button state.
 *
 * @param button_value Pointer to raw GPIO button value.
 * @param button_state Pointer to decoded button state.
 */
void read_push_buttons(int32_t* button_value, State* button_state)
{
    switch (*button_value) {
        case BUTTON1_MASK:
            *button_state = BUTTON_1;
            break;

        case BUTTON2_MASK:
            *button_state = BUTTON_2;
            break;

        case (BUTTON1_MASK | BUTTON2_MASK):
            *button_state = BOTH;
            break;

        default:
            *button_state = NONE;
            break;
    }
}

/**
 * @brief Determine LED output behavior based on button state.
 *
 * Implements static state to support timed blinking when both
 * buttons are pressed.
 *
 * @param button_state Pointer to current button state.
 * @param led_state    Pointer to LED output value.
 */
void publish_led_state(State* button_state, uint8_t* led_state)
{
    static uint32_t last_toggle_ms = 0;
    static bool led_on = false;

    uint32_t current_ms = STICKS; /* System tick in milliseconds */

    switch (*button_state) {
        case BUTTON_1:
            *led_state = 0x2;
            break;

        case BUTTON_2:
            *led_state = 0x1;
            break;

        case NONE:
            *led_state = 0x0;
            break;

        case BOTH:
            if (current_ms - last_toggle_ms >= 500) {
                led_on = !led_on;
                last_toggle_ms = current_ms;
            }
            *led_state = led_on ? 0xFF : 0x0;
            break;
    }
}

/**
 * @brief Perform direct hardware I/O.
 *
 * Reads button GPIO inputs and writes LED GPIO outputs.
 * Intended to run as the idle task.
 *
 * @param buttons Pointer to raw button storage.
 * @param leds    Pointer to LED output value.
 */
void hardware(int32_t* buttons, uint8_t* leds)
{
    /* Read buttons (active-low) */
    *buttons = GPIOPinRead(GPIO_PORTJ_BASE, GPIO_PIN_0 | GPIO_PIN_1);
    *buttons = ~(*buttons) & (BUTTON1_MASK | BUTTON2_MASK);

    /* Write LEDs */
    GPIOPinWrite(GPIO_PORTN_BASE, GPIO_PIN_0 | GPIO_PIN_1, *leds);
    GPIOPinWrite(GPIO_PORTF_BASE, GPIO_PIN_4, *leds);
}

/**
 * @brief Placeholder task with no functionality.
 *
 * @param _ctx Unused context pointer.
 */
void task_0(void* _ctx)
{
    return;
}
