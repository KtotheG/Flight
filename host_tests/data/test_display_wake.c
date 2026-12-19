/* Deterministic FreeRTOS stand-ins. Times are simulated ticks, not panel latency. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
typedef unsigned command;
static command commands[16];
static unsigned count, elapsed, arrival;
static bool signaled, inject_command;
static bool *display_wake = &signaled;

static int xQueueSend(command *queue, const command *value, unsigned ticks)
{
    assert(!ticks);
    if (count == 16) return 0;
    queue[count++] = *value;
    return pdTRUE;
}

static unsigned uxQueueMessagesWaiting(command *queue)
{
    assert(queue == commands);
    return count;
}

static int xQueueReceive(command *queue, command *value, unsigned ticks)
{
    if (!count) {
        elapsed += ticks;
        return 0;
    }
    *value = queue[0];
    --count;
    for (unsigned i = 0; i < count; ++i) queue[i] = queue[i + 1];
    return pdTRUE;
}

static void xSemaphoreGive(bool *signal) { *signal = true; }
static void wake_display(void);
static bool send_command(const command *value);

static int xSemaphoreTake(bool *signal, unsigned ticks)
{
    if (!*signal && ticks && arrival < ticks) {
        elapsed += arrival;
        if (inject_command) {
            command cmd = 42;
            assert(send_command(&cmd));
        } else {
            wake_display();
        }
    }
    if (!*signal) {
        elapsed += ticks;
        return 0;
    }
    *signal = false;
    return pdTRUE;
}

#include "display_wake.inc"

int main(void)
{
    command cmd = 0;
    for (arrival = 0; arrival < 500; ++arrival) {
        elapsed = 0;
        assert(!wait_for_display(&cmd));
        assert(elapsed == arrival && !count);
        elapsed = 0;
        inject_command = true;
        assert(wait_for_display(&cmd) && cmd == 42 && elapsed == arrival);
        inject_command = false;
    }
    elapsed = 0;
    for (unsigned i = 0; i < 100; ++i) wake_display();
    assert(!wait_for_display(&cmd) && !elapsed);
    assert(!wait_for_display(&cmd) && elapsed == 500);
    for (unsigned i = 0; i < 16; ++i) assert(send_command(&i));
    assert(!send_command(&cmd));
    wake_display();
    for (unsigned i = 0; i < 16; ++i)
        assert(wait_for_display(&cmd) && cmd == i && elapsed == 500);
    display_wake = NULL;
    wake_display();
    assert(!wait_for_display(&cmd) && elapsed == 1000);
    assert(send_command(&cmd) && wait_for_display(&cmd) && cmd == 15);
    puts("Display wake passed: 500 arrival phases, coalescing, FIFO, timeout and allocation fallback");
}
