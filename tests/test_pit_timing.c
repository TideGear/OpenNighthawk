#include "machine.h"

#include <stdio.h>

static machine_t machine;
static uint8_t memory[MEM_SIZE];

int main(void)
{
    machine.mem = memory;
    cpu_init(&machine.cpu, memory);
    machine.cpu.user = &machine;
    machine.ips = 9000000;
    machine.irq0_next = UINT64_MAX;
    machine.vsync_next = 2000;
    machine.pit_control_irq = 1;
    machine.cpu.icount = 1000;
    machine.cpu.flags &= ~F_IF;
    machine.cpu.halted = 1;

    /* Counter 0 in mode 0 still has OUT low. Reprogramming it holds an
     * interrupt, even while the new divisor has yet to be written. */
    pc_io_write(&machine.cpu, 0x43, 0x36, 1);
    const uint64_t deadline = machine.cpu.icount + 25;
    if (!machine.irq0_held || machine.irq0_hold_until != deadline) {
        fprintf(stderr, "PIT setup did not hold IRQ0\n");
        return 1;
    }
    machine_run(&machine, deadline - 1);
    if (!machine.irq0_held || (machine.pic_irr & 1)) {
        fprintf(stderr, "PIT IRQ released before its deadline\n");
        return 1;
    }
    /* Past the deadline, a host's run boundary is not a device event: the
     * interrupt stays held, however the run is sliced. */
    machine_run(&machine, deadline + 5);
    machine_run(&machine, deadline + 400);
    if (!machine.irq0_held || (machine.pic_irr & 1)) {
        fprintf(stderr, "PIT IRQ released at a host run boundary\n");
        return 1;
    }
    /* The next device event (vsync at 2000) takes it. */
    machine_run(&machine, 1999);
    if (!machine.irq0_held) {
        fprintf(stderr, "PIT IRQ released before the next device event\n");
        return 1;
    }
    machine_run(&machine, 2001);
    if (machine.irq0_held || !(machine.pic_irr & 1)) {
        fprintf(stderr, "PIT IRQ still held after the next device event\n");
        return 1;
    }
    return 0;
}
