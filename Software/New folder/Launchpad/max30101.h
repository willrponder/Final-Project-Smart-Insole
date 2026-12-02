#ifndef MAX30101_H
#define MAX30101_H

#include "max30101_i2c.h"

#define MAX30101_RED_CAPTURE_SAMPLES (512U)

/*
 * Starts a low-current, red-only test at 100 samples/second.
 * This starts short LED pulses; it does not make the LED continuously on.
 */
max30101_i2c_status_t max30101_start_red_pulse_test(void);

/*
 * Read the MAX30101 FIFO state and one red-channel sample.
 * These functions do not stop or shut down the sensor.
 */
max30101_i2c_status_t max30101_get_fifo_state(
    uint8_t *samples_available, uint8_t *overflow_count);
max30101_i2c_status_t max30101_read_red_fifo_sample(uint32_t *sample);

/*
 * Polls the sensor FIFO and captures red-only 18-bit samples into samples.
 * At 100 samples/second, 512 samples represent about 5.12 seconds.
 * The sensor is put into shutdown mode after capture completes.
 */
max30101_i2c_status_t max30101_capture_red_samples(
    volatile uint32_t *samples, uint16_t capacity,
    volatile uint16_t *samples_written, volatile uint8_t *fifo_overflows);

/* Stops conversions and places the sensor in shutdown mode. */
max30101_i2c_status_t max30101_shutdown(void);

#endif /* MAX30101_H */
