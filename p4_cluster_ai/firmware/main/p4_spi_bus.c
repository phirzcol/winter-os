#include "p4_spi_bus.h"

#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/spi_slave.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const int BUS_PINS[] = { 18, 17, 16, 15, 14, 6, 5, 4, 3, 2, 19 };
#define NUM_BUS_PINS ((int)(sizeof(BUS_PINS) / sizeof(BUS_PINS[0])))

static bool is_bus_pin(int pin)
{
    for (int i = 0; i < NUM_BUS_PINS; i++)
        if (BUS_PINS[i] == pin) return true;
    return false;
}

void p4bus_cmd_drive(int pin, const char *mode)
{
    if (pin < 0) {
        /* Release ALL bus pins back to high-Z inputs with pull-down */
        for (int i = 0; i < NUM_BUS_PINS; i++) {
            gpio_reset_pin((gpio_num_t)BUS_PINS[i]);
            gpio_set_direction((gpio_num_t)BUS_PINS[i], GPIO_MODE_INPUT);
            gpio_set_pull_mode((gpio_num_t)BUS_PINS[i], GPIO_PULLDOWN_ONLY);
        }
        printf("EVT bus_drive all=z\n");
        fflush(stdout);
        return;
    }
    if (!is_bus_pin(pin)) {
        printf("ERR invalid_bus_pin=%d\n", pin);
        fflush(stdout);
        return;
    }
    gpio_reset_pin((gpio_num_t)pin);
    if (mode[0] == 'z' || mode[0] == 'Z') {
        gpio_set_direction((gpio_num_t)pin, GPIO_MODE_INPUT);
        gpio_set_pull_mode((gpio_num_t)pin, GPIO_PULLDOWN_ONLY);
        printf("EVT bus_drive pin=%d state=z\n", pin);
    } else {
        int lvl = (mode[0] == '1') ? 1 : 0;
        gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
        gpio_set_level((gpio_num_t)pin, lvl);
        printf("EVT bus_drive pin=%d state=%d\n", pin, lvl);
    }
    fflush(stdout);
}

void p4bus_cmd_read(void)
{
    printf("EVT bus_read");
    for (int i = 0; i < NUM_BUS_PINS; i++) {
        int p = BUS_PINS[i];
        printf(" g%d=%d", p, gpio_get_level((gpio_num_t)p));
    }
    printf("\n");
    fflush(stdout);
}

/* ── SPI2 Full-Duplex DMA Master & Slave ────────────────────────────────── */
static bool                s_master_inited = false;
static bool                s_slave_inited  = false;
static spi_device_handle_t s_dev_s1        = NULL;
static spi_device_handle_t s_dev_s2        = NULL;
static int                 s_slave_rdy_pin = -1;

p4spi_frame_t *p4spi_alloc_frame(void)
{
    p4spi_frame_t *f = (p4spi_frame_t *)heap_caps_aligned_alloc(
        64, sizeof(p4spi_frame_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (f) memset(f, 0, sizeof(*f));
    return f;
}

int p4spi_master_init(int mhz)
{
    if (mhz < 1) mhz = 10;
    if (mhz > 40) mhz = 40;
    if (s_master_inited) {
        if (s_dev_s1) { spi_bus_remove_device(s_dev_s1); s_dev_s1 = NULL; }
        if (s_dev_s2) { spi_bus_remove_device(s_dev_s2); s_dev_s2 = NULL; }
        spi_bus_free(SPI2_HOST);
        s_master_inited = false;
    }

    /* Configure RDY inputs with pull-down so disconnected slave reads 0 */
    for (int i = 0; i < 2; i++) {
        gpio_num_t rdy = (i == 0) ? (gpio_num_t)P4BUS_S1_RDY_GPIO : (gpio_num_t)P4BUS_S2_RDY_GPIO;
        gpio_reset_pin(rdy);
        gpio_set_direction(rdy, GPIO_MODE_INPUT);
        gpio_set_pull_mode(rdy, GPIO_PULLDOWN_ONLY);
    }

    spi_bus_config_t buscfg = {
        .mosi_io_num     = P4BUS_MOSI_GPIO,
        .miso_io_num     = P4BUS_MISO_GPIO,
        .sclk_io_num     = P4BUS_CLK_GPIO,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = P4SPI_FRAME_BYTES,
    };
    esp_err_t err = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        printf("ERR spi_master_bus_init=%d\n", (int)err);
        return -1;
    }

    spi_device_interface_config_t dev1 = {
        .mode           = 0,
        .clock_speed_hz = mhz * 1000000,
        .spics_io_num   = P4BUS_CS_S1_GPIO,
        .queue_size     = 1,
        .cs_ena_pretrans  = 2,
        .cs_ena_posttrans = 2,
    };
    spi_device_interface_config_t dev2 = dev1;
    dev2.spics_io_num = P4BUS_CS_S2_GPIO;

    err = spi_bus_add_device(SPI2_HOST, &dev1, &s_dev_s1);
    if (err != ESP_OK) { printf("ERR spi_add_s1=%d\n", (int)err); return -2; }
    err = spi_bus_add_device(SPI2_HOST, &dev2, &s_dev_s2);
    if (err != ESP_OK) { printf("ERR spi_add_s2=%d\n", (int)err); return -3; }

    s_master_inited = true;
    printf("EVT spi_master_ready mhz=%d clk=%d mosi=%d miso=%d cs1=%d cs2=%d rdy1=%d rdy2=%d\n",
           mhz, P4BUS_CLK_GPIO, P4BUS_MOSI_GPIO, P4BUS_MISO_GPIO,
           P4BUS_CS_S1_GPIO, P4BUS_CS_S2_GPIO, P4BUS_S1_RDY_GPIO, P4BUS_S2_RDY_GPIO);
    fflush(stdout);
    return 0;
}

int p4spi_master_xfer(int slave_idx, const p4spi_frame_t *tx, p4spi_frame_t *rx, uint32_t timeout_ms)
{
    if (!s_master_inited) return -1;
    spi_device_handle_t dev = (slave_idx == 1) ? s_dev_s1 : s_dev_s2;
    gpio_num_t rdy_pin = (slave_idx == 1) ? (gpio_num_t)P4BUS_S1_RDY_GPIO : (gpio_num_t)P4BUS_S2_RDY_GPIO;

    /* Wait until slave asserts its RDY pin HIGH (DMA armed!) */
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000LL;
    while (gpio_get_level(rdy_pin) == 0) {
        if (esp_timer_get_time() >= deadline)
            return -2; /* timeout waiting for slave RDY */
        esp_rom_delay_us(20);
    }

    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length    = P4SPI_FRAME_BYTES * 8;
    t.tx_buffer = tx;
    t.rx_buffer = rx;

    esp_err_t err = spi_device_transmit(dev, &t);
    if (err != ESP_OK) return -3;
    return 0;
}

int p4spi_master_ping_timeout(int slave_idx, uint32_t *rtt_us, uint32_t timeout_ms)
{
    static p4spi_frame_t *s_ptx = NULL;
    static p4spi_frame_t *s_prx = NULL;
    if (!s_ptx) s_ptx = p4spi_alloc_frame();
    if (!s_prx) s_prx = p4spi_alloc_frame();
    if (!s_ptx || !s_prx) return -1;
    p4spi_frame_t *tx = s_ptx;
    p4spi_frame_t *rx = s_prx;
    tx->magic = P4SPI_MAGIC;
    tx->cmd   = SPICMD_PING;
    tx->token = 0x12345678u;
    tx->seq   = 1;
    for (int i = 0; i < P4SPI_LANES_F16; i++)
        tx->lanes[i] = (uint16_t)(i ^ 0xA55Au);

    int64_t t0 = esp_timer_get_time();
    int rc = p4spi_master_xfer(slave_idx, tx, rx, timeout_ms);
    if (rc == 0) {
        /* Second xfer retrieves the slave's echoed ping payload */
        tx->cmd = SPICMD_NOP;
        rc = p4spi_master_xfer(slave_idx, tx, rx, timeout_ms);
    }
    int64_t dt = esp_timer_get_time() - t0;
    if (rtt_us) *rtt_us = (uint32_t)(dt / 2);

    int ok = (rc == 0 && rx->magic == P4SPI_MAGIC && rx->cmd == SPICMD_ACK && rx->token == 0x12345678u);
    if (ok) {
        for (int i = 0; i < P4SPI_LANES_F16; i++) {
            if (rx->lanes[i] != (uint16_t)(i ^ 0xA55Au)) {
                ok = 0;
                rc = -10 - i;
                break;
            }
        }
    } else if (rc == 0) {
        rc = -4;
    }
    return ok ? 0 : rc;
}

int p4spi_master_ping(int slave_idx, uint32_t *rtt_us)
{
    return p4spi_master_ping_timeout(slave_idx, rtt_us, 2000);
}

static void IRAM_ATTR slave_post_setup_cb(spi_slave_transaction_t *trans)
{
    (void)trans;
    if (s_slave_rdy_pin >= 0)
        gpio_set_level((gpio_num_t)s_slave_rdy_pin, 1);
}

static void IRAM_ATTR slave_post_trans_cb(spi_slave_transaction_t *trans)
{
    (void)trans;
    if (s_slave_rdy_pin >= 0)
        gpio_set_level((gpio_num_t)s_slave_rdy_pin, 0);
}

int p4spi_slave_init(int slave_idx)
{
    if (s_slave_inited) return 0;

    s_slave_rdy_pin = (slave_idx == 1) ? P4BUS_S1_RDY_GPIO : P4BUS_S2_RDY_GPIO;
    gpio_reset_pin((gpio_num_t)s_slave_rdy_pin);
    gpio_set_direction((gpio_num_t)s_slave_rdy_pin, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)s_slave_rdy_pin, 0);

    /* Ensure the OTHER slave's RDY pin stays high-Z input! */
    int other_rdy = (slave_idx == 1) ? P4BUS_S2_RDY_GPIO : P4BUS_S1_RDY_GPIO;
    gpio_reset_pin((gpio_num_t)other_rdy);
    gpio_set_direction((gpio_num_t)other_rdy, GPIO_MODE_INPUT);

    /* Pull-up on CS so floating CS stays inactive */
    gpio_set_pull_mode((gpio_num_t)P4BUS_SLAVE_CS_GPIO, GPIO_PULLUP_ONLY);

    spi_bus_config_t buscfg = {
        .mosi_io_num     = P4BUS_MOSI_GPIO,
        .miso_io_num     = P4BUS_MISO_GPIO,
        .sclk_io_num     = P4BUS_CLK_GPIO,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = P4SPI_FRAME_BYTES,
    };
    spi_slave_interface_config_t slvcfg = {
        .spics_io_num  = P4BUS_SLAVE_CS_GPIO,
        .flags         = 0,
        .queue_size    = 1,
        .mode          = 0,
        .post_setup_cb = slave_post_setup_cb,
        .post_trans_cb = slave_post_trans_cb,
    };

    esp_err_t err = spi_slave_initialize(SPI2_HOST, &buscfg, &slvcfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        printf("ERR spi_slave_init=%d\n", (int)err);
        return -1;
    }
    s_slave_inited = true;
    printf("EVT spi_slave_ready role=S%d clk=%d mosi=%d miso=%d cs=%d rdy=%d\n",
           slave_idx, P4BUS_CLK_GPIO, P4BUS_MOSI_GPIO, P4BUS_MISO_GPIO,
           P4BUS_SLAVE_CS_GPIO, s_slave_rdy_pin);
    fflush(stdout);
    return 0;
}

int p4spi_slave_xfer(const p4spi_frame_t *tx, p4spi_frame_t *rx, uint32_t timeout_ms)
{
    if (!s_slave_inited) return -1;
    spi_slave_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length    = P4SPI_FRAME_BYTES * 8;
    t.tx_buffer = tx;
    t.rx_buffer = rx;
    TickType_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    esp_err_t err = spi_slave_transmit(SPI2_HOST, &t, ticks);
    return (err == ESP_OK) ? 0 : -2;
}
