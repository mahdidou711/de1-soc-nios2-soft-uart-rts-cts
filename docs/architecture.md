# System architecture

The values below are derived from `quartus/nios_system.qsys`, `quartus/soft_uart.qsf`, the VHDL files and the C sources.

## Processor and clocking

The Nios II Gen2 Fast (/f) processor has a 4 KiB instruction cache and a 2 KiB data cache. Reset and exception vectors are at `sdram.s1 + 0x0` and `sdram.s1 + 0x20`. The 50 MHz system clock is output `c1` of `sdram_pll`, fed by `CLOCK_50`; output `c0`, shifted by -3 ns, clocks the SDRAM.

For peripheral accesses the firmware sets address bit 31, for example `0x04000030` becomes `0x84000030`, to bypass the data cache.

## Data-master address map

End addresses are exclusive.

| Slave | Start | End | C address | IRQ |
|---|---:|---:|---:|---:|
| `sdram.s1`, 64 MiB | `0x00000000` | `0x04000000` | code and data | - |
| `Timer2.s1` | `0x04000000` | `0x04000020` | `0x84000000` | 4 |
| `Switches.s1`, 10-bit input | `0x04000020` | `0x04000030` | `0x84000020` | - |
| `UART_PIO.s1`, 2-bit input/output | `0x04000030` | `0x04000040` | `0x84000030` | - |
| `cpu.debug_mem_slave` | `0x04000800` | `0x04001000` | - | - |
| `LEDR.s1`, 10-bit output | `0x04001000` | `0x04001010` | `0x84001000` | - |
| `Onchip_memory.s1`, 8 KiB | `0x09000000` | `0x09002000` | unused | - |
| `JTAG_UART.avalon_jtag_slave` | `0x10001000` | `0x10001008` | `0x10001000` | 8 |
| `Interval_timer.s1` | `0x10002000` | `0x10002020` | unused | 0, disabled |

## Signal path

`UART_PIO` is configured in InOut mode, which gives separate input and output ports, with a reset value of 1. The top level connects them directly:

```vhdl
uart_pio_in <= uart_pio_out;   -- TX to RX, RTS_n to CTS_n
```

No UART signal is assigned to a pin. The seven-segment displays are held off.

## Interrupt sequence

Timer2 runs continuously with a reload value of 9599, one interrupt every 9600 cycles (192 us). The firmware enables IRQ 4 through `ienable = 0x10`. `interrupt_handler()` checks `ipending`, acknowledges the timer and calls `Timer2_irq()`, which:

1. derives RTS_n from the receive buffer state (`rx_ready`);
2. writes RTS_n and TX to `UART_PIO`;
3. reads `UART_PIO` and extracts RX and CTS_n;
4. runs one step of the transmitter, then one step of the receiver.

A TX level chosen by the transmitter reaches the line at the next interrupt. This constant delay of one period does not change any bit duration. The routine contains no wait and no console output. It has a budget of 9600 cycles; its execution time has not been measured.

## Transmitter

| State | Action |
|---|---|
| `TX_IDLE` | Drive the line high; leave when `tx_request` is set and CTS_n is low |
| `TX_START` | Drive the START bit, clear the counters |
| `TX_WAIT` | Count 13 interrupts; then choose `TX_SHIFT`, or `TX_DONE` after the STOP bit |
| `TX_SHIFT` | Drive the next bit, least significant first; the ninth pass drives the STOP bit |
| `TX_DONE` | Clear `tx_request` |

`TX_WAIT` and `TX_SHIFT` together give 14 interrupts per bit.

## Receiver

| State | Action |
|---|---|
| `RX_IDLE` | Wait for a low level |
| `RX_HALF_BIT` | Delay towards the middle of the START bit |
| `RX_CHECK_START` | Confirm the START bit, or count `start_errors` |
| `RX_WAIT` | Delay to the next sampling instant |
| `RX_SAMPLE` | Shift one data bit into `rx_shift` |
| `RX_CHECK_STOP` | Count `stop_errors`, deliver the byte, or count `overrun_count` |

Counting from the interrupt that first reads a low level as interrupt 0, the START bit is checked at 7, the data bits are sampled at 21, 35, 49, 63, 77, 91, 105 and 119, and the STOP bit at 133.

## Sharing data with the main loop

Single-byte `volatile` flags pass ownership between the main loop and the interrupt routine.

| Variable | Main loop | Interrupt routine |
|---|---|---|
| `tx_data` | Writes a byte while `tx_request` is 0 | Shifts it out during the frame |
| `tx_request` | Sets it after writing `tx_data` | Clears it after the STOP bit |
| `rx_data` | Copies it while `rx_ready` is 1 | Writes it only while the buffer is free |
| `rx_ready` | Clears it after the copy | Sets it when a byte is delivered |

The main loop copies `rx_data` before clearing `rx_ready`, so the receiver cannot replace a byte that has not been read. Console output stays in the main loop because the JTAG link is slow.

## Board signals used

| Signal | FPGA pin | Role |
|---|---|---|
| `CLOCK_50` | `PIN_AF14` | 50 MHz reference |
| `KEY[0]` | `PIN_AA14` | System reset, active low |
| `SW[0]` | `PIN_AB12` | Enable transmission |
| `SW[1]` | `PIN_AC12` | Hold the received byte |
| `LEDR[7:0]` | see `soft_uart.qsf` | Last byte consumed |
