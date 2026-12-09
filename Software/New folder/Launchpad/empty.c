/*
 * Copyright (c) 2021, Texas Instruments Incorporated
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * *  Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * *  Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * *  Neither the name of Texas Instruments Incorporated nor the names of
 *    its contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "ti_msp_dl_config.h"
#include "max30101_i2c.h"
#include "max30101.h"
#include "rs485_link.h"  

#define PPG_RING_CAPACITY (64U)

/* Polls in a row with data pending but no ack progress before the board
 * resets its RS-485 link (20 polls = about 2 s at 10 polls/s). */
#define RS485_STALL_POLLS (20U)

/*
 * Set to 0U to build and test the PPG-only path. The ADC channel and pin are
 * already configured by SysConfig as ADC0 channel 4 / PA22.
 */
#define PRESSURE_SAMPLING_ENABLE (1U)
#define PRESSURE_ADC_POLL_LIMIT (2000U)   /* ~1 ms max; a conversion takes ~15 us */

/* Sequence number pairs the pressure conversion with the serviced PPG sample. */
typedef struct {
    uint32_t sequence;
    uint32_t red_raw;
#if PRESSURE_SAMPLING_ENABLE
    uint16_t pressure_adc;
    bool pressure_valid;
#endif
} ppg_ring_entry_t;

volatile uint8_t g_part_id;
volatile max30101_i2c_status_t g_i2c_status;
volatile bool g_sensor_found;
volatile max30101_i2c_status_t g_led_test_status;
volatile bool g_led_test_started;
volatile uint8_t g_fifo_overflows;
volatile max30101_i2c_status_t g_ppg_service_status;
volatile bool g_ppg_streaming;
volatile uint32_t g_ppg_latest_red;
volatile uint32_t g_ppg_total_samples;
/* Counts old ring entries overwritten when there is no consumer yet. */

volatile uint32_t g_ppg_ring_overruns;
volatile uint16_t g_ppg_ring_head;
volatile uint16_t g_ppg_ring_tail;
volatile uint16_t g_ppg_ring_count;
volatile uint8_t g_ppg_fifo_samples_available;
volatile ppg_ring_entry_t g_ppg_ring[PPG_RING_CAPACITY];
#if PRESSURE_SAMPLING_ENABLE
volatile uint16_t g_pressure_latest_adc;
volatile uint32_t g_pressure_total_samples;
volatile uint32_t g_pressure_conversion_failures;
#endif

/*
 * Take one software-triggered ADC sample when a new PPG FIFO sample is
 * serviced. The pair is close in time, not a simultaneous hardware sample.
 */
#if PRESSURE_SAMPLING_ENABLE
static bool pressure_read_adc(uint16_t *sample)
{
    uint32_t timeout;

    DL_ADC12_clearInterruptStatus(
        ADC12_0_INST, DL_ADC12_INTERRUPT_MEM0_RESULT_LOADED);
    DL_ADC12_startConversion(ADC12_0_INST);

    for (timeout = 0U; timeout < PRESSURE_ADC_POLL_LIMIT; timeout++) {
        if (DL_ADC12_getRawInterruptStatus(
                ADC12_0_INST,
                DL_ADC12_INTERRUPT_MEM0_RESULT_LOADED) != 0U) {
            *sample = DL_ADC12_getMemResult(
                ADC12_0_INST, ADC12_0_ADCMEM_0);
            DL_ADC12_enableConversions(ADC12_0_INST);
            return true;
        }
    }

    /* Re-arm after a timeout so a later sample can try again. */
    DL_ADC12_enableConversions(ADC12_0_INST);
    return false;
}
#endif

/*
 * PPG plot buffer for the CCS Graph view (added).
 * Holds the last PLOT_LEN samples (3 s at 100 Hz), oldest at [0], newest at
 * [PLOT_LEN-1], so the graph scrolls like a monitor. In CCS: graph variable
 * g_ppg_plot, length 300, data type 16-bit unsigned.
 * Values are the 18-bit red sample shifted right by 2 to fit 16 bits.
 */
#define PLOT_LEN (500U)
volatile uint16_t g_ppg_plot[PLOT_LEN];

static void plot_push(uint32_t red_sample)
{
    uint16_t i;

    for (i = 0U; i < (PLOT_LEN - 1U); i++) {
        g_ppg_plot[i] = g_ppg_plot[i + 1U];
    }
    g_ppg_plot[PLOT_LEN - 1U] = (uint16_t) (red_sample >> 2);
}

/*
 * FSR plot buffer (added): same length and timing as g_ppg_plot, so index i in
 * both arrays is the same moment. Raw ADC counts 0-4095 (volts = counts x 3.3 / 4095).
 * In CCS: graph variable g_fsr_plot, length 300, data type 16-bit unsigned.
 * If an ADC conversion fails, the previous value is repeated.
 */
volatile uint16_t g_fsr_plot[PLOT_LEN];

static void fsr_plot_push(uint16_t pressure_sample, bool pressure_valid)
{
    uint16_t i;
    uint16_t value = pressure_valid ? pressure_sample : g_fsr_plot[PLOT_LEN - 1U];

    for (i = 0U; i < (PLOT_LEN - 1U); i++) {
        g_fsr_plot[i] = g_fsr_plot[i + 1U];
    }
    g_fsr_plot[PLOT_LEN - 1U] = value;
}

static void ppg_ring_push(uint32_t red_sample
#if PRESSURE_SAMPLING_ENABLE
    , uint16_t pressure_sample, bool pressure_valid
#endif
    )
{
    uint16_t head = g_ppg_ring_head;

    g_ppg_ring[head].sequence = g_ppg_total_samples;
    g_ppg_ring[head].red_raw = red_sample;
#if PRESSURE_SAMPLING_ENABLE
    g_ppg_ring[head].pressure_adc = pressure_sample;
    g_ppg_ring[head].pressure_valid = pressure_valid;
    if (pressure_valid) {
        g_pressure_latest_adc = pressure_sample;
        g_pressure_total_samples++;
    } else {
        g_pressure_conversion_failures++;
    }
#endif
    g_ppg_latest_red = red_sample;
    g_ppg_total_samples++;

    head++;
    if (head >= PPG_RING_CAPACITY) {
        head = 0U;
    }
    g_ppg_ring_head = head;

    if (g_ppg_ring_count < PPG_RING_CAPACITY) {
        g_ppg_ring_count++;
    } else {
        uint16_t tail = g_ppg_ring_tail + 1U;
        if (tail >= PPG_RING_CAPACITY) {
            tail = 0U;
        }
        g_ppg_ring_tail = tail;
        g_ppg_ring_overruns++;
    }
}


static uint8_t ppg_ring_ack_and_peek(uint32_t ack, rs485_sample_t *out,
    uint8_t max_count, uint32_t *first_sequence)
{
    uint16_t tail = g_ppg_ring_tail;
    uint16_t idx;
    uint8_t n = 0U;

    /* Drop samples the gateway confirmed it has (sequence < ack). An ack
     * ahead of anything produced (e.g. after this board reset) is ignored. */
    if ((ack != RS485_ACK_NONE) &&
        ((int32_t) (g_ppg_total_samples - ack) >= 0)) {
        while ((g_ppg_ring_count > 0U) &&
               ((int32_t) (g_ppg_ring[tail].sequence - ack) < 0)) {
            tail++;
            if (tail >= PPG_RING_CAPACITY) {
                tail = 0U;
            }
            g_ppg_ring_count--;
        }
        g_ppg_ring_tail = tail;
    }

    *first_sequence = (g_ppg_ring_count > 0U) ? g_ppg_ring[tail].sequence
                                              : g_ppg_total_samples;

    /* Copy the oldest unacknowledged samples WITHOUT removing them. */
    idx = tail;
    while ((n < max_count) && (n < g_ppg_ring_count)) {
        out[n].red_raw = g_ppg_ring[idx].red_raw;
#if PRESSURE_SAMPLING_ENABLE
        out[n].pressure_adc = g_ppg_ring[idx].pressure_valid
                                  ? g_ppg_ring[idx].pressure_adc
                                  : (uint16_t) RS485_PRESSURE_INVALID;
#else
        out[n].pressure_adc = (uint16_t) RS485_PRESSURE_INVALID;
#endif
        idx++;
        if (idx >= PPG_RING_CAPACITY) {
            idx = 0U;
        }
        n++;
    }

    return n;
}

/* Try to detect and start the MAX30101. Safe to call repeatedly. */
static void ppg_try_start(void)
{
    uint8_t part_id = 0U;

    g_i2c_status = max30101_i2c_read_part_id(&part_id);
    g_part_id = part_id;
    g_sensor_found =
        (g_i2c_status == MAX30101_I2C_OK) &&
        (g_part_id == MAX30101_EXPECTED_PART_ID);

    if (g_sensor_found) {
        g_led_test_status = max30101_start_red_pulse_test();
        g_led_test_started = (g_led_test_status == MAX30101_I2C_OK);
    } else {
        g_led_test_status = g_i2c_status;
        g_led_test_started = false;
    }

    g_ppg_service_status = g_led_test_status;
    g_ppg_streaming = g_led_test_started;
}

/*
 * Answer a gateway poll if one has arrived: drop what it acknowledged, then
 * send the oldest unacknowledged samples (up to 32). Called between sensor
 * samples as well as once per loop, so a reply is never held up by a long
 * batch of FIFO reads.
 */
static void rs485_service(void)
{
    uint32_t ack;

    if (rs485_poll_requested(&ack)) {
        static rs485_sample_t batch[RS485_MAX_SAMPLES];
        static uint32_t last_ack = RS485_ACK_NONE;
        static uint8_t stalled_polls = 0U;
        uint32_t first_sequence;
        uint8_t count = ppg_ring_ack_and_peek(ack, batch,
            (uint8_t) RS485_MAX_SAMPLES, &first_sequence);

        /*
         * Self-recovery. While we have data to send, every reply that gets
         * through moves the gateway's ack forward. If it stays put (or stays
         * "none") for RS485_STALL_POLLS polls, our replies are not arriving:
         * reset the UART and drop the backlog, as a restart would.
         */
        if ((count > 0U) && (ack == last_ack)) {
            if (++stalled_polls >= RS485_STALL_POLLS) {
                stalled_polls = 0U;
                last_ack = RS485_ACK_NONE;
                g_ppg_ring_tail = g_ppg_ring_head;
                g_ppg_ring_count = 0U;
                rs485_recover();
                return;   /* answer the next poll with fresh data */
            }
        } else {
            stalled_polls = 0U;
        }
        last_ack = ack;

        rs485_send_samples(first_sequence, batch, count);
    }
}

int main(void)
{

    SYSCFG_DL_init();
    rs485_init();

    delay_cycles(CPUCLK_FREQ / 10U);   /* give the sensor 100 ms to power up */
    ppg_try_start();

    while (1) {
        if (g_ppg_streaming) {
            uint8_t samples_available = 0U;
            uint8_t fifo_overflow_count = 0U;

            g_ppg_service_status = max30101_get_fifo_state(
                &samples_available, &fifo_overflow_count);
            g_ppg_fifo_samples_available = samples_available;
            g_fifo_overflows = fifo_overflow_count;

            while ((g_ppg_service_status == MAX30101_I2C_OK) &&
                   (samples_available > 0U)) {
                uint32_t red_sample;

                g_ppg_service_status =
                    max30101_read_red_fifo_sample(&red_sample);
                if (g_ppg_service_status != MAX30101_I2C_OK) {
                    break;
                }

                plot_push(red_sample);   /* update CCS graph buffer (added) */

#if PRESSURE_SAMPLING_ENABLE
                uint16_t pressure_sample = 0U;
                bool pressure_valid = pressure_read_adc(&pressure_sample);
                fsr_plot_push(pressure_sample, pressure_valid);   /* (added) */
                ppg_ring_push(red_sample, pressure_sample, pressure_valid);
#else
                ppg_ring_push(red_sample);
#endif
                samples_available--;
                g_ppg_fifo_samples_available = samples_available;

                rs485_service();   /* don't make the gateway wait */
            }
        }

        rs485_service();

        /*
         * If the sensor never started, or stopped responding, retry every
         * 0.5 s until it answers (e.g. it was still powering up at boot).
         */
        if (g_ppg_streaming && (g_ppg_service_status != MAX30101_I2C_OK)) {
            g_ppg_streaming = false;
        }
        if (!g_ppg_streaming) {
            static uint16_t retry_ticks = 0U;

            if (++retry_ticks >= 100U) {      /* 100 x 5 ms = 0.5 s */
                retry_ticks = 0U;
                ppg_try_start();
            }
        }


        /* Service the sensor more often than its 100 Hz sample interval. */
        delay_cycles(CPUCLK_FREQ / 200U);
    }
}
