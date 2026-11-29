# Build and run

## Prerequisites

The reference environment used Intel Quartus Prime 18.1.0 Build 625 Standard Edition with Platform Designer, and Intel FPGA Monitor Program 18.1 with its Nios II toolchain. The hardware is a Terasic DE1-SoC with its USB-Blaster II connection. No external wiring is needed.

Quartus 18.1 Lite supports the Cyclone V device, but availability of the Nios II/f core with a given license has not been verified.

## Generate and compile the hardware

1. Open `quartus/soft_uart.qpf` in Quartus Prime and `quartus/nios_system.qsys` in Platform Designer.
2. Check the address map against [architecture](architecture.md). Generate VHDL into `quartus/nios_system/`; generation also creates `quartus/nios_system.sopcinfo` for Monitor Program.
3. Run Processing > Start Compilation. Review the flow and Timing Analyzer reports, including the unconstrained paths. The programming file is `quartus/output_files/soft_uart.sof`.
4. In Tools > Programmer, select the DE-SoC hardware, detect the JTAG chain, associate `soft_uart.sof` with the FPGA and start programming.

## Compile and run the firmware

1. Open `quartus/software/soft_uart.amp` in Intel FPGA Monitor Program. It refers to `../nios_system.sopcinfo` and `../output_files/soft_uart.sof`.
2. Use Actions > Download System if the FPGA has not been programmed yet, then Actions > Compile & Load and Actions > Continue.

The project compiles `main_program.c`, `interrupt.c`, `sprint.c` and the JTAG UART driver with `-g -O1 -ffunction-sections -fverbose-asm -fno-inline`. Code and data are placed in SDRAM.

## Expected behaviour

1. With `SW0` and `SW1` down, nothing is sent.
2. Raise `SW0`: the console prints `Received byte: 0x55 (overruns=0)`, then the sequence from `0x0` to `0xFF`, repeating. Values are printed without zero padding. `LEDR7..0` follow the last byte.
3. Raise `SW1`: the byte in the receive buffer is no longer read and the next frame waits. Lower it: reception resumes without loss.
4. Lower `SW0`: the current frame completes and no new frame is requested.
5. `KEY0` resets the system.

These are the expected observations. See the [verification status](../README.md#verification-status-and-limits) for what has been checked on this revision.
