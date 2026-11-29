/*
 * Software UART, 8N1 frames with RTS/CTS flow control, on a Nios II.
 *
 * Timer2 interrupts every 192 us and one bit lasts 14 interrupts
 * (2688 us, about 372.02 baud). Each interrupt exchanges the line levels
 * through a single 2-bit PIO, then advances the transmitter and the
 * receiver state machines by one step.
 *
 * UART_PIO bits:   bit 0 = TX (out) / RX (in)
 *                  bit 1 = RTS_n (out) / CTS_n (in), both active low
 *
 * Switches:        SW0 = send bytes (0x55, then 0x00 to 0xFF, repeating)
 *                  SW1 = hold the received byte (exercises flow control)
 */

#include <stdint.h>
#include <stdio.h>
#include "sprint.h"
#include "nios2_ctrl_reg_macro.h"

/* Peripheral addresses. Bit 31 is set to bypass the data cache. */

#define TIMER2_BASE  (*(volatile unsigned int *)0x84000000)
#define SW           (*(volatile unsigned short *)0x84000020)
#define LEDR         (*(volatile unsigned short *)0x84001000)
#define UART_PIO     (*(volatile unsigned int *)0x84000030)

/* Transmitter states */
enum {
    TX_IDLE = 0,   /* line high, wait for a request and CTS_n low */
    TX_START,      /* drive the START bit */
    TX_WAIT,       /* hold the current bit */
    TX_SHIFT,      /* drive the next data bit or the STOP bit */
    TX_DONE        /* release the transmitter */
};

/* Receiver states */
enum {
    RX_IDLE = 0,    /* wait for the line to go low */
    RX_HALF_BIT,    /* delay to the middle of the START bit */
    RX_CHECK_START, /* reject a false START */
    RX_WAIT,        /* delay to the next sampling instant */
    RX_SAMPLE,      /* sample one data bit */
    RX_CHECK_STOP   /* check the STOP bit and deliver the byte */
};

/* Variables shared between the main loop and the interrupt routine */

volatile unsigned char tx_line = 1, rx_line = 1;
volatile unsigned char tx_request = 0, rx_ready = 0;
volatile unsigned char tx_data = 0, rx_data = 0;
volatile unsigned char cts_n = 0;
volatile unsigned int tx_counter = 0;
volatile unsigned int start_errors = 0, stop_errors = 0, overrun_count = 0;

/* State machine variables */

static unsigned char tx_state = TX_IDLE, rx_state = RX_IDLE;
static unsigned char tx_bit_count = 0, rx_bit_count = 0, rx_shift = 0;
static unsigned char tx_ticks = 0, rx_ticks = 0;

void uart_tx_step(void);
void uart_rx_step(void);

/* Timer2 interrupt routine */

void Timer2_irq(void)
{
    unsigned char rts_n = (rx_ready != 0) ? 1 : 0;
    unsigned int pio_value;

    UART_PIO  = ((unsigned int)rts_n << 1) | (tx_line & 0x01);
    pio_value = UART_PIO;

    rx_line = pio_value & 0x01;
    cts_n   = (pio_value >> 1) & 0x01;

    uart_tx_step();
    uart_rx_step();
}

/* Configure Timer2 and enable its interrupt */

static void init_timer(void)
{
    volatile unsigned int *timer = &TIMER2_BASE;
    /* 192 us at 50 MHz = 9600 cycles: the timer counts from 9599 down to 0. */
    unsigned int counter = 9599;

    *(timer + 1) = 0x8; /* CONTROL: stop the timer */
    *(timer + 0) = 0;   /* STATUS: clear a previous timeout */
    *(timer + 2) = counter & 0xFFFF;         /* PERIODL */
    *(timer + 3) = (counter >> 16) & 0xFFFF; /* PERIODH */

    /* START=1, CONT=1, ITO=1: periodic timer with interrupt. */
    *(timer + 1) = 0x7;
    NIOS2_WRITE_IENABLE(0x10); /* Enable IRQ4: Timer2 */
    NIOS2_WRITE_STATUS(1);     /* Enable interrupts globally */
}

/* Transmitter: one state per call */

void uart_tx_step(void)
{
    switch (tx_state) {
        case TX_IDLE:
            tx_line = 1;
            if ((tx_request == 1) && (cts_n == 0)) {
                tx_state = TX_START;
            }
            break;
        case TX_START:
            tx_line = 0;
            tx_bit_count = 0;
            tx_ticks = 0;
            tx_state = TX_WAIT;
            break;
        case TX_WAIT:
            if (tx_ticks == 12) {
                if (tx_bit_count != 9) {
                    tx_state = TX_SHIFT;
                } else {
                    tx_state = TX_DONE;
                }
            }
            tx_ticks++;
            break;
        case TX_SHIFT:
            tx_ticks = 0;
            if (tx_bit_count < 8) {
                tx_line = tx_data & 0x01; /* least significant bit first */
                tx_data >>= 1;
            } else {
                tx_line = 1;              /* STOP bit */
            }
            tx_bit_count++;
            tx_state = TX_WAIT;
            break;
        case TX_DONE:
            tx_request = 0;
            tx_line = 1;
            tx_state = TX_IDLE;
            break;
        default:
            tx_line = 1;
            tx_state = TX_IDLE;
            break;
    }
}

/* Receiver: one state per call */

void uart_rx_step(void)
{
    switch (rx_state) {
        case RX_IDLE:
            rx_ticks = 0;
            if (rx_line == 0) {
                rx_state = RX_HALF_BIT;
            }
            break;
        case RX_HALF_BIT:
            if (rx_ticks < 5) {
                rx_ticks++;
            } else {
                rx_state = RX_CHECK_START;
            }
            break;
        case RX_CHECK_START:
            if (rx_line == 0) {
                rx_ticks = 0;
                rx_bit_count = 0;
                rx_state = RX_WAIT;
            } else {
                start_errors++;
                rx_state = RX_IDLE;
            }
            break;
        case RX_WAIT:
            if (rx_ticks < 12) {
                rx_ticks++;
            } else {
                if (rx_bit_count < 8) {
                    rx_state = RX_SAMPLE;
                } else {
                    rx_state = RX_CHECK_STOP;
                }
            }
            break;
        case RX_SAMPLE:
            rx_ticks = 0;
            rx_bit_count++;
            rx_shift >>= 1;
            if (rx_line == 1) {
                rx_shift |= 0x80;
            }
            rx_state = RX_WAIT;
            break;
        case RX_CHECK_STOP:
            if (rx_line == 0) {
                stop_errors++;
            } else if (rx_ready == 0) {
                rx_data = rx_shift;
                rx_ready = 1;
            } else {
                overrun_count++;
            }
            rx_state = RX_IDLE;
            break;
        default:
            rx_state = RX_IDLE;
            break;
    }
}

/* Main program */

int main(void)
{
    char message[64];
    unsigned char rx_byte = 0;
    unsigned char tx_byte = 0;
    unsigned char first_byte = 1;

    UART_PIO = 0x01; /* idle line, ready to receive */
    LEDR = 0;
    init_timer();

    while (1) {
        /* 1. Request a transmission */
        if ((SW & 0x0001) && (tx_request == 0)) {
            if (first_byte == 1) {
                tx_byte = 0x55;
                first_byte = 0;
            } else {
                tx_byte = (unsigned char)tx_counter;
                tx_counter++;
                if (tx_counter > 255) {
                    tx_counter = 0;
                }
            }
            tx_data = tx_byte;
            tx_request = 1;
        }

        /* 2. Consume and display the received byte */
        if ((rx_ready == 1) && ((SW & 0x0002) == 0)) {
            rx_byte = rx_data;
            rx_ready = 0;

            LEDR = rx_byte;
            sprint(message, "Received byte: 0x%X (overruns=%u)", rx_byte, overrun_count);
            puts(message);
        }
    }
}
