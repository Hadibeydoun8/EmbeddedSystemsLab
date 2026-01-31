#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "inc/hw_memmap.h"
#include "driverlib/debug.h"
#include "driverlib/gpio.h"
#include "driverlib/sysctl.h"
#include "driverlib/watchdog.h"

#include "scheduler/scheduler.h"

#ifdef DEBUG
void __error__(char *pcFilename, uint32_t ui32Line)
{
    while (1);
}
#endif

/* ---------------- GPIO Pins ---------------- */
#define BUTTON1_MASK GPIO_PIN_0  // PJ0
#define BUTTON2_MASK GPIO_PIN_1  // PJ1

#define LED_B1   GPIO_PIN_0      // PN0 - BUTTON_1 feedback
#define LED_B2   GPIO_PIN_1      // PN1 - BUTTON_2 feedback
#define LED_WDG  GPIO_PIN_4      // PF4 - Watchdog state

/* ---------------- Types ---------------- */
typedef enum {
    BUTTON_1,
    BUTTON_2,
    NONE
} State;

typedef struct {
    int32_t* button_value;
    State*   button_state;
    uint8_t* led_state;

    uint8_t  b1_count;           // BUTTON_1 press count
    uint32_t first_press_time;   // start of 10s window
    bool     wdg_armed;          // watchdog armed flag

    uint32_t last_blink;         // for fast blink
    bool     blink_state;        // for LED blink toggle
} TaskContext;

/* ---------------- Prototypes ---------------- */
void read_push_buttons_task(void* ctx);
void publish_led_state_task(void* ctx);
void watchdog_control_task(void* ctx);
void hardware_task(void* ctx);

void read_push_buttons(int32_t* button_value, State* button_state);
void publish_led_state(State* button_state, uint8_t* led_state);
void hardware(int32_t* buttons, uint8_t* leds, TaskContext* ctx);

/* ---------------- Main ---------------- */
int main(void)
{
    /* ---------------- Enable peripherals ---------------- */
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPION);
    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPION));

    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOF);
    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOF));

    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOJ);
    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOJ));

    /* Watchdog */
    SysCtlPeripheralEnable(SYSCTL_PERIPH_WDOG0);
    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_WDOG0));

    WatchdogReloadSet(WATCHDOG0_BASE, SysCtlClockGet());
    WatchdogEnable(WATCHDOG0_BASE);

    /* ---------------- Configure GPIO ---------------- */
    GPIOPinTypeGPIOOutput(GPIO_PORTN_BASE, LED_B1 | LED_B2);
    GPIOPinTypeGPIOOutput(GPIO_PORTF_BASE, LED_WDG);

    GPIOPinTypeGPIOInput(GPIO_PORTJ_BASE, BUTTON1_MASK | BUTTON2_MASK);
    GPIOPadConfigSet(GPIO_PORTJ_BASE,
                     BUTTON1_MASK | BUTTON2_MASK,
                     GPIO_STRENGTH_8MA,
                     GPIO_PIN_TYPE_STD_WPU);

    /* Startup LED pattern (reset indicator) */
    GPIOPinWrite(GPIO_PORTN_BASE, LED_B1 | LED_B2, LED_B1 | LED_B2);
    SysCtlDelay(SysCtlClockGet() / 6);
    GPIOPinWrite(GPIO_PORTN_BASE, LED_B1 | LED_B2, 0);

    /* ---------------- Shared context ---------------- */
    int32_t button_value = 0;
    State button_state = NONE;
    uint8_t led_state = 0;

    TaskContext ctx = {
        &button_value,
        &button_state,
        &led_state,
        0,      // b1_count
        0,      // first_press_time
        false,  // wdg_armed
        0,      // last_blink
        false   // blink_state
    };

    /* ---------------- Tasks ---------------- */
    Task t_buttons = { read_push_buttons_task, 20,  CRITICAL, 0, &ctx };
    Task t_leds    = { publish_led_state_task, 100, NON_CRITICAL, 0, &ctx };
    Task t_wdg     = { watchdog_control_task, 10,  CRITICAL, 0, &ctx };
    Task t_idle    = { hardware_task, 5, IDLE, 0, &ctx };

    Task* tasks[] = { &t_buttons, &t_leds, &t_wdg, &t_idle };

    /* ---------------- Start scheduler ---------------- */
    Sinit();
    Srun(tasks, sizeof(tasks) / sizeof(tasks[0]));
}

/* ---------------- Task Wrappers ---------------- */
void read_push_buttons_task(void* ctx)
{
    TaskContext* c = (TaskContext*)ctx;
    read_push_buttons(c->button_value, c->button_state);
}

void publish_led_state_task(void* ctx)
{
    TaskContext* c = (TaskContext*)ctx;
    publish_led_state(c->button_state, c->led_state);
}

void watchdog_control_task(void* ctx)
{
    TaskContext* c = (TaskContext*)ctx;
    uint32_t now = STICKS;

    switch (*c->button_state) {

        case BUTTON_1:
            /* BUTTON_1 press flashes PN0 */
            GPIOPinWrite(GPIO_PORTN_BASE, LED_B1, LED_B1);
            SysCtlDelay(SysCtlClockGet() / 60);
            GPIOPinWrite(GPIO_PORTN_BASE, LED_B1, 0);

            /* Start counting window if first press */
            if (c->b1_count == 0) {
                c->first_press_time = now;
            }

            /* Window timeout */
            if ((now - c->first_press_time) > 10000) {
                c->b1_count = 0;
                c->first_press_time = now;
            }

            c->b1_count++;

            /* Arm watchdog */
            if (c->b1_count >= 6) {
                c->wdg_armed = true;
            }
            break;

        case BUTTON_2:
            /* BUTTON_2 cancels counting - flash PN1 */
            GPIOPinWrite(GPIO_PORTN_BASE, LED_B2, LED_B2);
            SysCtlDelay(SysCtlClockGet() / 30);
            GPIOPinWrite(GPIO_PORTN_BASE, LED_B2, 0);

            c->b1_count = 0;
            c->first_press_time = 0;
            c->wdg_armed = false;
            break;

        default:
            break;
    }
}

void hardware_task(void* ctx)
{
    TaskContext* c = (TaskContext*)ctx;
    hardware(c->button_value, c->led_state, c);
}

/* ---------------- Logic ---------------- */
void read_push_buttons(int32_t* button_value, State* button_state)
{
    static int32_t prev = 0;
    int32_t curr = *button_value;
    int32_t rising = curr & ~prev;

    if (rising & BUTTON1_MASK) {
        *button_state = BUTTON_1;
    } else if (rising & BUTTON2_MASK) {
        *button_state = BUTTON_2;
    } else {
        *button_state = NONE;
    }

    prev = curr;
}

void publish_led_state(State* button_state, uint8_t* led_state)
{
    switch (*button_state) {
        case BUTTON_1:
            *led_state = LED_B1;
            break;
        case BUTTON_2:
            *led_state = LED_B2;
            break;
        default:
            *led_state = 0;
            break;
    }
}

void hardware(int32_t* buttons, uint8_t* leds, TaskContext* ctx)
{
    /* Read buttons (active-low) */
    *buttons = GPIOPinRead(GPIO_PORTJ_BASE, BUTTON1_MASK | BUTTON2_MASK);
    *buttons = ~(*buttons) & (BUTTON1_MASK | BUTTON2_MASK);

    /* Write LEDs for button feedback */
    GPIOPinWrite(GPIO_PORTN_BASE, LED_B1 | LED_B2, *leds);

    /* Watchdog state visualization */
    if (ctx->wdg_armed) {
        /* PF4 fast blink (100ms) while armed */
        if (STICKS - ctx->last_blink >= 100) {
            ctx->blink_state = !ctx->blink_state;
            GPIOPinWrite(GPIO_PORTF_BASE, LED_WDG,
                         ctx->blink_state ? LED_WDG : 0);
            ctx->last_blink = STICKS;
        }
        /* Do NOT reload WDG → system will reset eventually */
    } else {
        /* Reset blink state and reload WDG */
        GPIOPinWrite(GPIO_PORTF_BASE, LED_WDG, 0);
        WatchdogReloadSet(WATCHDOG0_BASE, SysCtlClockGet());
    }
}
