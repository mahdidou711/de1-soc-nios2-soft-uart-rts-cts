# DE1-SoC Nios II software UART with RTS/CTS

A Nios II/f system on a Terasic DE1-SoC implements a serial link entirely in
software: 8N1 framing, interrupt-driven transmitter and receiver state
machines, and RTS/CTS hardware-style flow control. The four signals share one
2-bit PIO and are looped back inside the FPGA, so the demonstration needs no
external wiring.

## System architecture

```mermaid
flowchart LR
    subgraph FPGA["Cyclone V FPGA"]
        CPU["Nios II/f<br/>50 MHz"]
        BUS{{"Avalon-MM interconnect"}}
        TMR["Timer2<br/>192 us"]
        PIO["UART_PIO<br/>2 bits, InOut<br/>0x04000030"]
        LOOP["VHDL loopback<br/>in_port = out_port"]
        IO["Switches and LEDR PIOs"]
        CON["JTAG UART"]
        RAMC["SDRAM controller"]
        CPU <--> BUS
        BUS <--> TMR
        BUS <--> PIO
        BUS <--> IO
        BUS <--> CON
        BUS <--> RAMC
        TMR -- "IRQ 4" --> CPU
        PIO -- "bit 0 TX, bit 1 RTS_n" --> LOOP
        LOOP -- "bit 0 RX, bit 1 CTS_n" --> PIO
    end
    RAMC <--> SDRAM[("64 MiB SDRAM<br/>code and data")]
    CON <--> HOST["Host console"]
    IO <--> BOARD["SW0, SW1, red LEDs"]
```

## One 2-bit PIO for four signals

| Bit | Output (written) | Input (read) |
|---:|---|---|
| 0 | TX | RX |
| 1 | RTS_n | CTS_n |

TX, RX, RTS_n and CTS_n could each use a separate 1-bit PIO. Grouping them in
`UART_PIO` at `0x04000030` reduces the CPU traffic on the Avalon bus:

- each interrupt performs **one write and one read at a single address**,
  instead of two writes and two reads spread over four peripherals;
- the signals are packed and extracted directly with masks and shifts;
- both outputs change on the same clock edge, and both inputs are sampled by
  the same read.

```c
UART_PIO  = ((unsigned int)rts_n << 1) | (tx_line & 0x01);
pio_value = UART_PIO;
rx_line   = pio_value & 0x01;
cts_n     = (pio_value >> 1) & 0x01;
```

The firmware accesses the register at `0x84000030`: setting address bit 31
bypasses the data cache. The reset value `1` leaves the line idle and the
receiver ready. The saving is a transfer count that follows from the design;
the interrupt execution time was not measured.

## Timing

| Quantity | Value |
|---|---|
| Timer2 period | 9600 cycles at 50 MHz = 192 us |
| Interrupts per bit | 14 |
| Bit duration | 2.688 ms |
| Bit rate | 372.02 baud |
| Frame | START, 8 data bits (LSB first), 1 STOP, no parity |
| Frame duration | 140 interrupts = 26.88 ms |

The receiver checks the START bit 7 interrupts after detecting it, then samples
every 14 interrupts, close to the middle of each bit.

## Transmitter state machine

Each interrupt executes exactly one state.

```mermaid
stateDiagram-v2
    [*] --> TX_IDLE
    TX_IDLE --> TX_START : tx_request and CTS_n low
    TX_START --> TX_WAIT : drive START, clear counters
    TX_WAIT --> TX_WAIT : count ticks
    TX_WAIT --> TX_SHIFT : 12 ticks reached, bits remain
    TX_WAIT --> TX_DONE : 12 ticks reached, STOP sent
    TX_SHIFT --> TX_WAIT : drive data bit or STOP
    TX_DONE --> TX_IDLE : clear tx_request
```

## Receiver state machine

```mermaid
stateDiagram-v2
    [*] --> RX_IDLE
    RX_IDLE --> RX_HALF_BIT : line low
    RX_HALF_BIT --> RX_HALF_BIT : count to 5
    RX_HALF_BIT --> RX_CHECK_START : half bit elapsed
    RX_CHECK_START --> RX_WAIT : line still low
    RX_CHECK_START --> RX_IDLE : false START, count start error
    RX_WAIT --> RX_WAIT : count to 12
    RX_WAIT --> RX_SAMPLE : fewer than 8 bits read
    RX_WAIT --> RX_CHECK_STOP : 8 bits read
    RX_SAMPLE --> RX_WAIT : shift in one bit
    RX_CHECK_STOP --> RX_IDLE : deliver byte or count error
```

At the STOP bit, a low line counts a stop error. A valid byte goes to the
one-byte receive buffer if it is free; otherwise it counts an overrun and the
previous byte is kept.

## RTS/CTS flow control

RTS_n is low while the receive buffer is free. The transmitter starts a frame
only when CTS_n is low; a frame already started always runs to its STOP bit.

```mermaid
sequenceDiagram
    participant M as Main loop
    participant T as Transmitter
    participant R as Receiver
    M->>T: tx_data, tx_request = 1
    T->>R: frame (CTS_n low)
    R->>R: rx_ready = 1 during the STOP bit
    R-->>T: RTS_n high, seen as CTS_n
    M->>T: next request
    Note over T: stays idle while CTS_n is high
    M->>R: read rx_data, rx_ready = 0
    R-->>T: RTS_n low
    T->>R: next frame
```

The receiver raises RTS_n about half a bit before the transmitter finishes its
STOP bit, so the looped-back transmitter sees a full buffer before it can start
the next frame.

## Running the demonstration

| Control | Effect |
|---|---|
| `SW0` up | Send `0x55`, then `0x00` to `0xFF`, repeating |
| `SW1` up | Leave the received byte unread, which blocks the next frame |
| `KEY0` | Reset the system |
| `LEDR7..0` | Last byte consumed |

The JTAG UART console prints lines such as
`Received byte: 0x55 (overruns=0)`. See the [build guide](docs/build.md) to
generate the hardware and load the firmware, and
[System architecture](docs/architecture.md) for the address map and details.

## Quartus results

Quartus Prime 18.1 Standard, device `5CSEMA5F31C6`. These figures come from the
compilation of the initial revision of this design.

| Resource | Use |
|---|---:|
| Logic (ALMs) | 2,127 / 32,070 (7 %) |
| Registers | 3,190 |
| Pins | 178 |
| Block memory bits | 131,200 |
| DSP blocks / PLLs | 3 / 1 |

| Timing check | Worst slack over all analyzed corners |
|---|---:|
| Setup | +9.021 ns |
| Hold | +0.138 ns |
| Recovery | +13.632 ns |
| Removal | +0.281 ns |
| Minimum pulse width | +1.000 ns |

Total negative slack is zero on the constrained paths, with an Fmax of
91.08 MHz for the 50 MHz system clock in the slow 85 °C model.

## Verification status and limits

- **Board:** the initial revision was observed on a DE1-SoC: the byte sequence
  on the JTAG console, transmission stopping and resuming with `SW0`, and flow
  control holding data without loss with `SW1`. The check was visual; no
  waveform or bit duration was measured.
- **This revision:** identifiers, comments and console messages were rewritten
  in English afterwards. It has been checked by host C compilation and VHDL
  syntax analysis only. It has not been compiled in Quartus, linked for Nios II
  or run on a board.
- The loopback stays inside the FPGA. Transmitter and receiver share one clock,
  so the setup says nothing about tolerance to a bit-rate mismatch between two
  devices, and no signal reaches a pin.
- The firmware prints the overrun count only. Start and stop error counters are
  kept in memory, and received bytes are not compared automatically with sent
  bytes.
- The constraints file declares the clocks only. The timing report lists 28
  unconstrained input ports and 49 unconstrained output ports, so the slack
  values do not cover I/O timing.

## Repository layout

```text
quartus/            Quartus project, Platform Designer system, VHDL, constraints
quartus/software/   Nios II firmware and Monitor Program project
docs/               Architecture and build notes
```

## License

The [MIT License](LICENSE) covers the original contributions by Mehdi Bouama.
`sprint.c` and `sprint.h` remain under the GNU LGPL version 2 or later
([LGPL-2.1 text](LICENSE-LGPL-2.1)). See [NOTICE](NOTICE) for the base design
and third-party files.
