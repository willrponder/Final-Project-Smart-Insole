#ifndef RS485_LINK_H
#define RS485_LINK_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Half-duplex RS-485 link through the SN65HVD75 (IC3).
 *   UART0 TX  PA23 -> D
 *   UART0 RX  PA26 <- R   (R13 pulls R high while the receiver is off)
 *   Dir       PA6  -> DE + RE (high = transmit, low = receive; R12 pulls low)
 *
 * The Arduino is the bus master. A node only transmits after it receives a
 * valid poll addressed to it.
 *
 * Poll (master -> node), 10 bytes:
 *   0xAA 0x55 | addr | 0x01 | ack_sequence (u32 LE) | crc16 (LE)
 *   ack_sequence = the next sequence number the master still needs.
 *   The node discards samples before it and (re)sends from there, so a
 *   reply lost on the bus is sent again on the next poll.
 *   0xFFFFFFFF = no ack yet (master just started): send the oldest samples.
 *
 * Response (node -> master), 11 + 5*N bytes:
 *   0xAA 0x55 | addr | 0x81 | N | first_sequence (u32 LE) |
 *   N x { red (u24 LE), pressure (u16 LE, 0xFFFF = conversion failed) } |
 *   crc16 (LE)
 *
 * CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF), computed over every byte
 * after the two sync bytes up to (not including) the CRC itself.
 */

/* Give every board on the chain a different address (1..254). */
#define RS485_NODE_ADDRESS      (3U)

#define RS485_SYNC0             (0xAAU)
#define RS485_SYNC1             (0x55U)
#define RS485_CMD_READ_SAMPLES  (0x01U)
#define RS485_RSP_SAMPLES       (0x81U)

#define RS485_MAX_SAMPLES       (32U)
#define RS485_PRESSURE_INVALID  (0xFFFFU)
#define RS485_ACK_NONE          (0xFFFFFFFFUL)

typedef struct {
    uint32_t red_raw;       /* 18-bit MAX30101 red sample */
    uint16_t pressure_adc;  /* 12-bit FSR ADC count, or RS485_PRESSURE_INVALID */
} rs485_sample_t;

/* Call once after SYSCFG_DL_init(). Puts the transceiver in receive mode. */
void rs485_init(void);

/* Call every main-loop pass. Returns true once per valid poll for this node
 * and stores the poll's ack_sequence (or RS485_ACK_NONE). */
bool rs485_poll_requested(uint32_t *ack_sequence);

/* Reset the UART and the receive state, as a restart would. Call when
 * replies are evidently not getting through. */
void rs485_recover(void);

/* Blocking send of one response packet; returns to receive mode afterwards. */
void rs485_send_samples(uint32_t first_sequence,
    const rs485_sample_t *samples, uint8_t count);

#endif /* RS485_LINK_H */
