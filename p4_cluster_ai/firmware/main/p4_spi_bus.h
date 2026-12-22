#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Soldered 1 cm Left-Header Bus Pinout (Waveshare ESP32-P4-Pico):
 *   Shared straight across all 3 Picos:
 *     CLK  = GPIO 18 (Pin 4)
 *     MOSI = GPIO 17 (Pin 5, BUS_D0)
 *     MISO = GPIO 16 (Pin 6, BUS_D1)
 *     D2   = GPIO 15 (Pin 7, reserved for QSPI/Octal)
 *     D3   = GPIO 14 (Pin 9, reserved for QSPI/Octal)
 *     S1_RDY = GPIO 6 (Pin 10, driven ONLY by Stage-1 slave)
 *     S2_RDY = GPIO 5 (Pin 11, driven ONLY by Stage-2 slave)
 *     D6   = GPIO 4  (Pin 12, reserved)
 *     D7   = GPIO 3  (Pin 14, reserved)
 *   Per-slot Chip Select:
 *     Master (Pico #1): CS_S1 = GPIO 2 (Pin 15) -> Stage-1 (Pico #3) GPIO 2
 *                       CS_S2 = GPIO 19 (Pin 2) -> Stage-2 (Pico #2) GPIO 2
 *     Slaves (S1 & S2): CS_IN = GPIO 2 (Pin 15)
 */
#define P4BUS_CLK_GPIO      18
#define P4BUS_MOSI_GPIO     17
#define P4BUS_MISO_GPIO     16
#define P4BUS_S1_RDY_GPIO    6
#define P4BUS_S2_RDY_GPIO    5
#define P4BUS_CS_S1_GPIO     2
#define P4BUS_CS_S2_GPIO    19
#define P4BUS_SLAVE_CS_GPIO  2

#define P4SPI_MAGIC         0x53503432u /* "SP42" */
#define P4SPI_LANES_F16     (4 * 512)   /* 2048 fp16 = 4096 bytes */
#define P4SPI_FRAME_BYTES   4160        /* 64-byte aligned DMA frame (16B hdr + 4096B lanes + 48B pad) */

typedef enum {
    SPICMD_NOP      = 0,
    SPICMD_RESET    = 1,
    SPICMD_SNAPSHOT = 2,
    SPICMD_REWIND   = 3,
    SPICMD_SYNC_SMP = 4,
    SPICMD_PREFILL  = 5,
    SPICMD_DECODE   = 6,
    SPICMD_PING     = 7,
    SPICMD_ACK      = 8,
    SPICMD_CONFIG   = 9, /* flags: bit15=is_final, bits[14:8]=l0, bits[7:0]=l1 */
} p4spi_cmd_t;

typedef struct {
    uint32_t magic;
    uint16_t cmd;
    uint16_t flags;
    uint32_t token;
    uint32_t seq;
    uint16_t lanes[P4SPI_LANES_F16];
    uint8_t  pad[P4SPI_FRAME_BYTES - 16 - P4SPI_LANES_F16 * 2];
} p4spi_frame_t;
_Static_assert(sizeof(p4spi_frame_t) == P4SPI_FRAME_BYTES, "frame size mismatch");

/* Pin-walk continuity & short-circuit tester (safe before SPI init) */
void p4bus_cmd_drive(int pin, const char *mode);
void p4bus_cmd_read(void);

/* SPI2 Full-Duplex DMA Master (Pico #1) */
int  p4spi_master_init(int mhz);
int  p4spi_master_xfer(int slave_idx, const p4spi_frame_t *tx, p4spi_frame_t *rx, uint32_t timeout_ms);
int  p4spi_master_ping(int slave_idx, uint32_t *rtt_us);
int  p4spi_master_ping_timeout(int slave_idx, uint32_t *rtt_us, uint32_t timeout_ms);

/* SPI2 Full-Duplex DMA Slave (slave_idx: 1 = Stage-1 / Pico #3, 2 = Stage-2 / Pico #2) */
int  p4spi_slave_init(int slave_idx);
int  p4spi_slave_xfer(const p4spi_frame_t *tx, p4spi_frame_t *rx, uint32_t timeout_ms);

/* DMA-aligned frame allocator (internal SRAM, 64B aligned) */
p4spi_frame_t *p4spi_alloc_frame(void);

#ifdef __cplusplus
}
#endif
