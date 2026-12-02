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

volatile uint8_t g_part_id;
volatile max30101_i2c_status_t g_i2c_status;
volatile bool g_sensor_found;
volatile max30101_i2c_status_t g_led_test_status;
volatile bool g_led_test_started;
volatile uint32_t g_red_samples[MAX30101_RED_CAPTURE_SAMPLES];
volatile int16_t g_red_ac_samples[MAX30101_RED_CAPTURE_SAMPLES];
volatile uint16_t g_red_sample_count;
volatile uint8_t g_fifo_overflows;
volatile max30101_i2c_status_t g_capture_status;
volatile bool g_capture_done;

static uint32_t median3(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t t;

    if (a > b) { t = a; a = b; b = t; }
    if (b > c) { t = b; b = c; c = t; }
    if (a > b) { t = a; a = b; b = t; }

    return b;
}

static void median3_in_place(volatile uint32_t *samples, uint16_t count)
{
    if (count < 3U) return;

    uint32_t previous = samples[0];
    uint32_t current = samples[1];

    for (uint16_t i = 1U; i + 1U < count; i++) {
        uint32_t next = samples[i + 1U];
        samples[i] = median3(previous, current, next);
        previous = current;
        current = next;
    }
}

static void make_ac_samples(void)
{
    uint16_t count = g_red_sample_count;
    if (count == 0U) return;

    /* Q8 baseline tracker: 1/64 update is about a 0.25 Hz cutoff at 100 Hz. */
    int32_t baseline_q8 = (int32_t)g_red_samples[0] * 256;

    for (uint16_t i = 0U; i < count; i++) {
        int32_t sample = (int32_t)g_red_samples[i];
        int32_t sample_q8 = sample * 256;
        baseline_q8 += (sample_q8 - baseline_q8) / 64;

        int32_t ac = sample - (baseline_q8 / 256);
        if (ac > INT16_MAX) ac = INT16_MAX;
        if (ac < INT16_MIN) ac = INT16_MIN;
        g_red_ac_samples[i] = (int16_t)ac;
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

    if (g_led_test_started) {
        g_capture_status = max30101_capture_red_samples(g_red_samples,
            MAX30101_RED_CAPTURE_SAMPLES, &g_red_sample_count,
            &g_fifo_overflows);
    } else {
        g_capture_status = g_led_test_status;
    }

    if ((g_capture_status == MAX30101_I2C_OK) &&
    (g_red_sample_count >= 3U)) {
    median3_in_place(g_red_samples, g_red_sample_count);
    }

    make_ac_samples();

    g_capture_done = true;

    while (1) {
    }
}
