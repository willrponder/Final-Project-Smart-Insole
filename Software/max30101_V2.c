#include "max30101.h"

#include "ti_msp_dl_config.h"

#define MAX30101_REG_FIFO_WR_PTR  (0x04U)
#define MAX30101_REG_OVF_COUNTER  (0x05U)
#define MAX30101_REG_FIFO_RD_PTR  (0x06U)
#define MAX30101_REG_FIFO_DATA    (0x07U)
#define MAX30101_REG_FIFO_CONFIG  (0x08U)
#define MAX30101_REG_MODE_CONFIG  (0x09U)
#define MAX30101_REG_SPO2_CONFIG  (0x0AU)
#define MAX30101_REG_LED1_PA      (0x0CU) /* Red LED */
#define MAX30101_REG_LED2_PA      (0x0DU) /* IR LED */
#define MAX30101_REG_LED3_PA      (0x0EU) /* Green LED */
#define MAX30101_REG_LED4_PA      (0x0FU) /* Green LED (driver 2) */
#define MAX30101_REG_MULTI_LED_1  (0x11U) /* SLOT2[6:4] | SLOT1[2:0] */
#define MAX30101_REG_MULTI_LED_2  (0x12U) /* SLOT4[6:4] | SLOT3[2:0] */

#define MAX30101_MODE_RESET       (0x40U)
#define MAX30101_MODE_SHUTDOWN    (0x80U)
#define MAX30101_MODE_RED_ONLY    (0x02U)
#define MAX30101_MODE_MULTI_LED   (0x07U)


/* Multi-LED slot code: 3 = green (LED3 + LED4 drivers). */
#define MAX30101_SLOT_GREEN       (0x03U)

/*
 * 1 = green LED only (multi-LED mode, green in SLOT1, other slots off).
 * 0 = original red-only heart-rate mode.
 * With one active slot the FIFO still holds one 3-byte sample per sample
 * period, so max30101_read_red_fifo_sample() and the rest of the firmware
 * work unchanged; the "red" variables simply contain green data.
 */
#define MAX30101_USE_GREEN        (1U)

/*
 * SPO2_CONFIG fields:
 *   ADC range = 4096 nA, sample rate = 100 samples/s,
 *   pulse width = 411 us (18-bit sample).
 */
#define MAX30101_SPO2_CONFIG_100SPS_18BIT (0x27U)

/* LED pulse current, 0.2 mA per LSB: 0x20 = about 6.4 mA. */
#define MAX30101_RED_TEST_CURRENT_CODE (0x20U)
#define MAX30101_GREEN_CURRENT_CODE    (0x20U)

#define MAX30101_RESET_POLL_COUNT (10U)

static max30101_i2c_status_t max30101_reset_and_wait(void)
{
    max30101_i2c_status_t status;
    uint8_t mode_config;

    status = max30101_i2c_write_register(
        MAX30101_REG_MODE_CONFIG, MAX30101_MODE_RESET);
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    for (uint8_t attempt = 0U; attempt < MAX30101_RESET_POLL_COUNT; attempt++) {
        /* Allow the sensor's internal reset to complete before polling. */
        delay_cycles(CPUCLK_FREQ / 1000U);

        status = max30101_i2c_read_registers(
            MAX30101_REG_MODE_CONFIG, &mode_config, 1U);
        if (status != MAX30101_I2C_OK) {
            return status;
        }

        if ((mode_config & MAX30101_MODE_RESET) == 0U) {
            return MAX30101_I2C_OK;
        }
    }

    return MAX30101_I2C_TIMEOUT;
}

max30101_i2c_status_t max30101_start_red_pulse_test(void)
{
    max30101_i2c_status_t status;
    uint8_t part_id;

    status = max30101_i2c_read_part_id(&part_id);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    if (part_id != MAX30101_EXPECTED_PART_ID) {
        return MAX30101_I2C_BAD_DEVICE;
    }

    status = max30101_reset_and_wait();
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    /* Clear FIFO pointers and configure one-sample averaging with rollover. */
    status = max30101_i2c_write_register(MAX30101_REG_FIFO_WR_PTR, 0x00U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(MAX30101_REG_OVF_COUNTER, 0x00U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(MAX30101_REG_FIFO_RD_PTR, 0x00U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(MAX30101_REG_FIFO_CONFIG, 0x10U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    status = max30101_i2c_write_register(
        MAX30101_REG_SPO2_CONFIG, MAX30101_SPO2_CONFIG_100SPS_18BIT);
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    /* Red and IR off; both green drivers on. */
    status = max30101_i2c_write_register(MAX30101_REG_LED1_PA, 0x00U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(MAX30101_REG_LED2_PA, 0x00U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(
        MAX30101_REG_LED3_PA, MAX30101_GREEN_CURRENT_CODE);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(
        MAX30101_REG_LED4_PA, MAX30101_GREEN_CURRENT_CODE);
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    /* SLOT1 = green, SLOT2..4 = off. */
    status = max30101_i2c_write_register(
        MAX30101_REG_MULTI_LED_1, MAX30101_SLOT_GREEN);
    if (status != MAX30101_I2C_OK) {
        return status;
    }
    status = max30101_i2c_write_register(MAX30101_REG_MULTI_LED_2, 0x00U);
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    /* Select multi-LED mode last, which starts the green pulses. */
    return max30101_i2c_write_register(
        MAX30101_REG_MODE_CONFIG, MAX30101_MODE_MULTI_LED);
}

    /* Keep the non-red LED channels off; set a low initial red current. */
    //status = max30101_i2c_write_register(MAX30101_REG_LED2_PA, 0x00U);
    //if (status != MAX30101_I2C_OK) {
    //    return status;
    //}
    //status = max30101_i2c_write_register(MAX30101_REG_LED3_PA, 0x00U);
    //if (status != MAX30101_I2C_OK) {
    //    return status;
    //}
    //status = max30101_i2c_write_register(
    //    MAX30101_REG_LED1_PA, MAX30101_RED_TEST_CURRENT_CODE);
    //if (status != MAX30101_I2C_OK) {
    //    return status;
    //}

    /* Select red-only heart-rate mode last, which starts the sample pulses. */
    //return max30101_i2c_write_register(
    //    MAX30101_REG_MODE_CONFIG, MAX30101_MODE_RED_ONLY);
//}

max30101_i2c_status_t max30101_get_fifo_state(
    uint8_t *samples_available, uint8_t *overflow_count)
{
    uint8_t fifo_state[3];
    max30101_i2c_status_t status;

    if ((samples_available == 0) || (overflow_count == 0)) {
        return MAX30101_I2C_BAD_ARGUMENT;
    }

    *samples_available = 0U;
    *overflow_count = 0U;

    status = max30101_i2c_read_registers(
        MAX30101_REG_FIFO_WR_PTR, fifo_state, sizeof(fifo_state));
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    uint8_t write_ptr = (uint8_t) (fifo_state[0] & 0x1FU);
    uint8_t read_ptr  = (uint8_t) (fifo_state[2] & 0x1FU);

    *overflow_count = (uint8_t) (fifo_state[1] & 0x1FU);
    *samples_available =
        (uint8_t) ((write_ptr - read_ptr) & 0x1FU);

    /* Equal pointers mean empty OR completely full (32 samples). The
     * overflow counter tells them apart. */
    if ((write_ptr == read_ptr) && (*overflow_count != 0U)) {
        *samples_available = 32U;
    }

    return MAX30101_I2C_OK;
}

max30101_i2c_status_t max30101_read_red_fifo_sample(uint32_t *sample)
{
    uint8_t raw_sample[3];
    max30101_i2c_status_t status;

    if (sample == 0) {
        return MAX30101_I2C_BAD_ARGUMENT;
    }

    status = max30101_i2c_read_registers(
        MAX30101_REG_FIFO_DATA, raw_sample, sizeof(raw_sample));
    if (status != MAX30101_I2C_OK) {
        return status;
    }

    *sample =
        ((((uint32_t) raw_sample[0]) << 16) |
            (((uint32_t) raw_sample[1]) << 8) |
            (uint32_t) raw_sample[2]) &
        0x3FFFFU;

    return MAX30101_I2C_OK;
}

max30101_i2c_status_t max30101_capture_red_samples(
    volatile uint32_t *samples, uint16_t capacity,
    volatile uint16_t *samples_written, volatile uint8_t *fifo_overflows)
{
    max30101_i2c_status_t status = MAX30101_I2C_OK;
    uint8_t fifo_state[3];
    uint8_t raw_sample[3];

    if ((samples == 0) || (capacity == 0U) ||
        (samples_written == 0) || (fifo_overflows == 0)) {
        return MAX30101_I2C_BAD_ARGUMENT;
    }

    *samples_written = 0U;
    *fifo_overflows = 0U;

    while (*samples_written < capacity) {
        /*
         * The three consecutive registers are FIFO_WR_PTR, OVF_COUNTER,
         * and FIFO_RD_PTR. Both pointers are five bits wide.
         */
        status = max30101_i2c_read_registers(
            MAX30101_REG_FIFO_WR_PTR, fifo_state, sizeof(fifo_state));
        if (status != MAX30101_I2C_OK) {
            break;
        }

        *fifo_overflows = (uint8_t) (fifo_state[1] & 0x1FU);

        uint8_t write_ptr = (uint8_t) (fifo_state[0] & 0x1FU);
        uint8_t read_ptr  = (uint8_t) (fifo_state[2] & 0x1FU);
        uint8_t available =
            (uint8_t) ((write_ptr - read_ptr) & 0x1FU);

        while ((available > 0U) && (*samples_written < capacity)) {
            status = max30101_i2c_read_registers(
                MAX30101_REG_FIFO_DATA, raw_sample, sizeof(raw_sample));
            if (status != MAX30101_I2C_OK) {
                break;
            }

            samples[*samples_written] =
                ((((uint32_t) raw_sample[0]) << 16) |
                    (((uint32_t) raw_sample[1]) << 8) |
                    (uint32_t) raw_sample[2]) &
                0x3FFFFU;

            (*samples_written)++;
            available--;
        }

        if (status != MAX30101_I2C_OK) {
            break;
        }

        /*
         * Poll at 10 ms intervals. This is much faster than the 32-sample
         * FIFO can fill at the configured 100 samples/second.
         */
        delay_cycles(CPUCLK_FREQ / 100U);
    }

    max30101_i2c_status_t shutdown_status = max30101_shutdown();
    if (status == MAX30101_I2C_OK) {
        status = shutdown_status;
    }

    return status;
}

max30101_i2c_status_t max30101_shutdown(void)
{
    return max30101_i2c_write_register(
        MAX30101_REG_MODE_CONFIG, MAX30101_MODE_SHUTDOWN);
}
