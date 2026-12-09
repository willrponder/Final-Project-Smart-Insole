#include "max30101_i2c.h"

#include "ti_msp_dl_config.h"

#define MAX30101_I2C_MAX_BURST       (8U)
#define MAX30101_I2C_TIMEOUT_SPINS   (20000U)   /* a few ms; a transfer takes <1 ms */

#define MAX30101_I2C_ERROR_INTERRUPTS                                      \
    (DL_I2C_INTERRUPT_CONTROLLER_NACK |                                   \
        DL_I2C_INTERRUPT_CONTROLLER_ARBITRATION_LOST)

#define MAX30101_I2C_CLEARABLE_INTERRUPTS                                 \
    (MAX30101_I2C_ERROR_INTERRUPTS |                                      \
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE |                             \
        DL_I2C_INTERRUPT_CONTROLLER_RX_DONE)

/*
 * MSPM0 I2C_ERR_13 workaround: wait at least three I2C functional-clock
 * cycles after starting a controller transfer before polling its status.
 */
static void max30101_i2c_errata_delay(void)
{
    DL_I2C_ClockConfig clock_config;
    uint32_t i2c_clock_hz;
    uint32_t cycles;

    DL_I2C_getClockConfig(I2C_0_INST, &clock_config);

    switch (clock_config.clockSel) {
        case DL_I2C_CLOCK_BUSCLK:
            i2c_clock_hz = CPUCLK_FREQ;
            break;
        case DL_I2C_CLOCK_MFCLK:
            i2c_clock_hz = 4000000U;
            break;
        default:
            /* Safe fallback for an unexpected clock-source selection. */
            delay_cycles(100U);
            return;
    }

    if (i2c_clock_hz == 0U) {
        delay_cycles(100U);
        return;
    }

    cycles = 3U * ((uint32_t) clock_config.divideRatio + 1U) *
             (CPUCLK_FREQ / i2c_clock_hz);
    delay_cycles(cycles);
}

static void max30101_i2c_clear_status(void)
{
    DL_I2C_clearInterruptStatus(
        I2C_0_INST, MAX30101_I2C_CLEARABLE_INTERRUPTS);
}

static bool max30101_i2c_wait_idle(void)
{
    uint32_t timeout = MAX30101_I2C_TIMEOUT_SPINS;

    while (timeout-- > 0U) {
        uint32_t status = DL_I2C_getControllerStatus(I2C_0_INST);

        if ((status & DL_I2C_CONTROLLER_STATUS_ERROR) != 0U) {
            return false;
        }

        if ((status & DL_I2C_CONTROLLER_STATUS_IDLE) != 0U) {
            return true;
        }
    }

    return false;
}

static max30101_i2c_status_t max30101_i2c_wait_for_done(
    uint32_t done_interrupt)
{
    uint32_t timeout = MAX30101_I2C_TIMEOUT_SPINS;

    while (timeout-- > 0U) {
        uint32_t errors = DL_I2C_getRawInterruptStatus(
            I2C_0_INST, MAX30101_I2C_ERROR_INTERRUPTS);

        if (errors != 0U ||
            (DL_I2C_getControllerStatus(I2C_0_INST) &
                DL_I2C_CONTROLLER_STATUS_ERROR) != 0U) {
            max30101_i2c_clear_status();
            return MAX30101_I2C_BUS_ERROR;
        }

        if (DL_I2C_getRawInterruptStatus(I2C_0_INST, done_interrupt) != 0U) {
            DL_I2C_clearInterruptStatus(I2C_0_INST, done_interrupt);
            return MAX30101_I2C_OK;
        }
    }

    max30101_i2c_clear_status();
    return MAX30101_I2C_TIMEOUT;
}

/*
 * Send bytes as a controller transmitter. stop_after_transfer=false is used
 * for a register-address phase immediately followed by a repeated START/read.
 */
static max30101_i2c_status_t max30101_i2c_transmit(
    const uint8_t *data, uint8_t length, bool stop_after_transfer)
{
    uint16_t bytes_loaded;
    max30101_i2c_status_t result;

    if ((data == 0) || (length == 0U) ||
        (length > MAX30101_I2C_MAX_BURST)) {
        return MAX30101_I2C_BAD_ARGUMENT;
    }

    if (!max30101_i2c_wait_idle()) {
        return MAX30101_I2C_BUS_ERROR;
    }

    DL_I2C_flushControllerTXFIFO(I2C_0_INST);
    max30101_i2c_clear_status();

    bytes_loaded =
        DL_I2C_fillControllerTXFIFO(I2C_0_INST, data, (uint16_t) length);
    if (bytes_loaded != (uint16_t) length) {
        DL_I2C_flushControllerTXFIFO(I2C_0_INST);
        return MAX30101_I2C_BUS_ERROR;
    }

    DL_I2C_startControllerTransferAdvanced(I2C_0_INST,
        MAX30101_I2C_ADDRESS, DL_I2C_CONTROLLER_DIRECTION_TX,
        (uint16_t) length, DL_I2C_CONTROLLER_START_ENABLE,
        stop_after_transfer ? DL_I2C_CONTROLLER_STOP_ENABLE
                            : DL_I2C_CONTROLLER_STOP_DISABLE,
        DL_I2C_CONTROLLER_ACK_DISABLE);

    max30101_i2c_errata_delay();
    result = max30101_i2c_wait_for_done(DL_I2C_INTERRUPT_CONTROLLER_TX_DONE);
    if (result != MAX30101_I2C_OK) {
        return result;
    }

    if (stop_after_transfer && !max30101_i2c_wait_idle()) {
        return MAX30101_I2C_BUS_ERROR;
    }

    return MAX30101_I2C_OK;
}

max30101_i2c_status_t max30101_i2c_write_register(
    uint8_t reg, uint8_t value)
{
    const uint8_t packet[2] = {reg, value};

    return max30101_i2c_transmit(packet, sizeof(packet), true);
}

max30101_i2c_status_t max30101_i2c_read_registers(
    uint8_t first_reg, uint8_t *data, uint8_t length)
{
    max30101_i2c_status_t result;
    uint8_t received = 0U;
    uint32_t timeout;

    if ((data == 0) || (length == 0U) ||
        (length > MAX30101_I2C_MAX_BURST)) {
        return MAX30101_I2C_BAD_ARGUMENT;
    }

    /*
     * Write the register address without STOP, then issue a repeated START
     * for the read phase, as used by the MAX30101 register-read transaction.
     */
    result = max30101_i2c_transmit(&first_reg, 1U, false);
    if (result != MAX30101_I2C_OK) {
        return result;
    }

    DL_I2C_flushControllerRXFIFO(I2C_0_INST);
    max30101_i2c_clear_status();

    DL_I2C_startControllerTransferAdvanced(I2C_0_INST,
        MAX30101_I2C_ADDRESS, DL_I2C_CONTROLLER_DIRECTION_RX,
        (uint16_t) length, DL_I2C_CONTROLLER_START_ENABLE,
        DL_I2C_CONTROLLER_STOP_ENABLE, DL_I2C_CONTROLLER_ACK_DISABLE);

    max30101_i2c_errata_delay();

    timeout = MAX30101_I2C_TIMEOUT_SPINS;
    while (received < length) {
        if ((DL_I2C_getRawInterruptStatus(
                 I2C_0_INST, MAX30101_I2C_ERROR_INTERRUPTS) != 0U) ||
            ((DL_I2C_getControllerStatus(I2C_0_INST) &
                 DL_I2C_CONTROLLER_STATUS_ERROR) != 0U)) {
            max30101_i2c_clear_status();
            return MAX30101_I2C_BUS_ERROR;
        }

        if (!DL_I2C_isControllerRXFIFOEmpty(I2C_0_INST)) {
            data[received++] = DL_I2C_receiveControllerData(I2C_0_INST);
            timeout = MAX30101_I2C_TIMEOUT_SPINS;
        } else if (timeout-- == 0U) {
            max30101_i2c_clear_status();
            return MAX30101_I2C_TIMEOUT;
        }
    }

    result = max30101_i2c_wait_for_done(DL_I2C_INTERRUPT_CONTROLLER_RX_DONE);
    if (result != MAX30101_I2C_OK) {
        return result;
    }

    if (!max30101_i2c_wait_idle()) {
        return MAX30101_I2C_BUS_ERROR;
    }

    return MAX30101_I2C_OK;
}

max30101_i2c_status_t max30101_i2c_read_part_id(uint8_t *part_id)
{
    if (part_id == 0) {
        return MAX30101_I2C_BAD_ARGUMENT;
    }

    return max30101_i2c_read_registers(
        MAX30101_REG_PART_ID, part_id, 1U);
}
