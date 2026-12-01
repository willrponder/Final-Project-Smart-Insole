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
volatile uint16_t g_red_sample_count;
volatile uint8_t g_fifo_overflows;
volatile max30101_i2c_status_t g_capture_status;
volatile bool g_capture_done;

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
    g_capture_done = true;

    while (1) {
    }
}
