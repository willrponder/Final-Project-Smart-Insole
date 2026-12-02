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

#define PPG_RING_CAPACITY (64U)

/*
 * Set to 0U to build and test the PPG-only path. The ADC channel and pin are
 * already configured by SysConfig as ADC0 channel 4 / PA22.
 */
#define PRESSURE_SAMPLING_ENABLE (1U)
#define PRESSURE_ADC_POLL_LIMIT (10000U)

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

int main(void)
{
    uint8_t part_id = 0;

    SYSCFG_DL_init();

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

#if PRESSURE_SAMPLING_ENABLE
                uint16_t pressure_sample = 0U;
                bool pressure_valid = pressure_read_adc(&pressure_sample);
                ppg_ring_push(red_sample, pressure_sample, pressure_valid);
#else
                ppg_ring_push(red_sample);
#endif
                samples_available--;
                g_ppg_fifo_samples_available = samples_available;
            }
        }

        /* Service the sensor more often than its 100 Hz sample interval. */
        delay_cycles(CPUCLK_FREQ / 200U);
    }
}
