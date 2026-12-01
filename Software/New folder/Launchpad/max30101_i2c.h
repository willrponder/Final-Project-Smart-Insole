#ifndef MAX30101_I2C_H
#define MAX30101_I2C_H

#include <stdbool.h>
#include <stdint.h>

/*
 * MAX30101 uses a 7-bit I2C address. Do not shift this address; DriverLib
 * expects the unshifted 7-bit value.
 */
#define MAX30101_I2C_ADDRESS       (0x57U)
#define MAX30101_REG_PART_ID       (0xFFU)
#define MAX30101_EXPECTED_PART_ID  (0x15U)

typedef enum {
    MAX30101_I2C_OK = 0,
    MAX30101_I2C_BAD_ARGUMENT,
    MAX30101_I2C_TIMEOUT,
    MAX30101_I2C_BUS_ERROR,
    MAX30101_I2C_BAD_DEVICE
} max30101_i2c_status_t;

/*
 * These functions use the SysConfig I2C instance named I2C_0.
 * Read/write lengths are limited to the MSPM0 I2C FIFO size (8 bytes).
 */
max30101_i2c_status_t max30101_i2c_write_register(
    uint8_t reg, uint8_t value);

max30101_i2c_status_t max30101_i2c_read_registers(
    uint8_t first_reg, uint8_t *data, uint8_t length);

max30101_i2c_status_t max30101_i2c_read_part_id(uint8_t *part_id);

#endif /* MAX30101_I2C_H */
