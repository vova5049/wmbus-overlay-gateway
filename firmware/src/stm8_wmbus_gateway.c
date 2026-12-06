#include <stdint.h>

#include "wmbus_format_a.h"

#define REG8(address) (*(volatile uint8_t *)(address))
#define PB_ODR REG8(0x5005)
#define PB_DDR REG8(0x5007)
#define PB_CR1 REG8(0x5008)
#define PD_ODR REG8(0x500F)
#define PD_DDR REG8(0x5011)
#define PD_CR1 REG8(0x5012)
#define CLK_DIVR REG8(0x50C0)
#define CLK_PCKENR1 REG8(0x50C3)
#define SPI1_CR1 REG8(0x5200)
#define SPI1_CR2 REG8(0x5201)
#define SPI1_SR REG8(0x5203)
#define SPI1_DR REG8(0x5204)
#define TIM4_CR1 REG8(0x52E0)
#define TIM4_SR1 REG8(0x52E5)
#define TIM4_EGR REG8(0x52E6)
#define TIM4_PSCR REG8(0x52E8)
#define TIM4_ARR REG8(0x52E9)

#define SPI_CS 0x10u
#define SPI_SCK 0x20u
#define SPI_MOSI 0x40u
#define RADIO_SDN 0x80u

enum {
    CMD_RX = 0x61, CMD_READY = 0x62, CMD_STANDBY = 0x63,
    CMD_LOCKRX = 0x65, CMD_ABORT = 0x67, CMD_FLUSH_RX = 0x71,
    STATE_READY = 0x03, STATE_LOCK = 0x0F, STATE_RX = 0x33,
    STATE_STANDBY = 0x40,
    REG_STATE = 0xC1, REG_RSSI = 0xC8, REG_RX_COUNT = 0xE7,
    REG_IRQ = 0xFA, REG_FIFO = 0xFF,
    IRQ_DONE = 0x0001, IRQ_DISCARDED = 0x0002, IRQ_FIFO_ERROR = 0x0040,
    IRQ_SYNC = 0x2000
};

enum {
    ST_STARTING = 1, ST_RX = 2, ST_BAD_ID = 0x81,
    ST_CLOCK_ERROR = 0x82, ST_VCO_ERROR = 0x83, ST_RX_ERROR = 0x84,
    ST_REGISTER_ERROR = 0x85
};

#define SLOT_COUNT 3u
#define SLOT_VALID 0xA5u

/* Version 1 RAM interface. Keep byte offsets in sync with apator_wmbus_gateway.tcl.
 * Each slot is 260 bytes. All multi-byte fields have an explicit wire order. */
struct gateway_slot {
    uint8_t valid;
    uint8_t seq_hi;
    uint8_t seq_lo;
    uint8_t rssi;
    uint8_t telegram[WMBUS_A_MAX_DATA];
};

struct gateway_ram {
    uint8_t magic[4];
    uint8_t version;
    uint8_t status;
    uint8_t radio_part;
    uint8_t radio_version;
    uint8_t syncs;
    uint8_t good;
    uint8_t invalid;
    uint8_t incomplete;
    uint8_t recoveries;
    uint8_t state;
    uint8_t detail;
    uint8_t reserved;
    struct gateway_slot slots[SLOT_COUNT];
};

typedef char check_slot_size[sizeof(struct gateway_slot) == 260 ? 1 : -1];
typedef char check_mailbox_size[sizeof(struct gateway_ram) == 796 ? 1 : -1];

volatile __at (0x0400) struct gateway_ram gateway;

/* Diagnostic counters for RX tuning, outside the v1 interface. 16-bit values
 * are big-endian as SDCC stores them on STM8. RSSI buckets: raw RSSI_LEVEL
 * (dBm = raw/2 - 130), bucket = (raw - 28) / 4, clamped to 0..7, i.e. 2 dB
 * steps from -116 dBm. The stack starts at 0x07FF and needs < 64 bytes. */
struct gateway_diag {
    uint8_t magic[2];
    uint16_t syncs;
    uint16_t len_bad;
    uint16_t crc_bad;
    uint16_t timeout;
    uint16_t overflow;
    uint16_t discarded;
    uint16_t ready_end;
    uint16_t good;
    uint16_t sync_rssi[8];
    uint16_t good_rssi[8];
    uint8_t max_available;
    uint8_t reserved;
    uint16_t early_abort;
};
typedef char check_diag_size[sizeof(struct gateway_diag) == 54 ? 1 : -1];
volatile __at (0x0720) struct gateway_diag diag;

/* RX tuning set, written over SWIM (tools/apator_rx_diag.tcl). main() loads
 * the defaults at boot. Write apply = 0xA5 and the firmware zeroes diag and
 * initialises the radio again with these values. */
struct gateway_tune {
    uint8_t magic[2];
    uint8_t apply;
    uint8_t qi;          /* SPIRIT1 QI 0x3A: SQI_TH 7:6, PQI_TH 5:2, SQI_EN, PQI_EN */
    uint8_t chflt;       /* SPIRIT1 CHFLT 0x1D */
    uint8_t rssi_th;     /* SPIRIT1 RSSI_TH 0x22, 2 * (dBm + 130) */
    uint8_t early_crc;   /* 1: abort at the first bad block CRC */
    uint8_t reserved;
};
typedef char check_tune_size[sizeof(struct gateway_tune) == 8 ? 1 : -1];
volatile __at (0x0760) struct gateway_tune tune;
#define TUNE_APPLY 0xA5u

static uint8_t rssi_bucket(uint8_t raw)
{
    if (raw < 28u) {
        return 0;
    }
    raw = (uint8_t)((raw - 28u) >> 2);
    return raw > 7u ? 7u : raw;
}
static uint8_t wire[WMBUS_A_MAX_WIRE];
static uint8_t telegram[WMBUS_A_MAX_DATA];
static uint8_t next_slot;
static uint16_t sequence;
static uint8_t ticks;

static uint8_t now_ms(void)
{
    if (TIM4_SR1 & 1u) {
        TIM4_SR1 = 0;
        ++ticks;
    }
    return ticks;
}

static void delay_ms(uint8_t milliseconds)
{
    uint8_t start = now_ms();
    while ((uint8_t)(now_ms() - start) < milliseconds) {
    }
}

static uint8_t spi_byte(uint8_t tx)
{
    SPI1_DR = tx;
    while ((SPI1_SR & 0x01u) == 0u) {
    }
    return SPI1_DR;
}

static void spi_gap(void)
{
    /* About 10 us at 16 MHz. */
    for (volatile uint8_t delay = 0; delay < 16u; ++delay) {
    }
}

static void spi_begin(uint8_t operation, uint8_t address)
{
    PB_ODR &= (uint8_t)~SPI_CS;
    /* Hold CSn low for >= 2 us before SCLK, per the SPIRIT1 datasheet. */
    spi_gap();
    spi_byte(operation);
    spi_byte(address);
}

static void spi_end(void)
{
    while (SPI1_SR & 0x80u) {
    }
    /* Bench test: SPIRIT1 ignored a command
     * strobe when CSn rose right after BSY cleared. Only a pause before the
     * CSn rising edge made STANDBY work; pauses elsewhere did not. */
    spi_gap();
    PB_ODR |= SPI_CS;
    spi_gap();
}

static void radio_read(uint8_t address, uint8_t *bytes, uint8_t length)
{
    spi_begin(0x01, address);
    while (length-- != 0u) {
        *bytes++ = spi_byte(0);
    }
    spi_end();
}

static uint8_t radio_read_reg(uint8_t address)
{
    uint8_t value;
    radio_read(address, &value, 1);
    return value;
}

static void radio_write(uint8_t address, uint8_t value)
{
    spi_begin(0x00, address);
    spi_byte(value);
    spi_end();
}

static void radio_update(uint8_t address, uint8_t clear, uint8_t set)
{
    radio_write(address, (radio_read_reg(address) & (uint8_t)~clear) | set);
}

static void radio_command(uint8_t command)
{
    spi_begin(0x80, command);
    spi_end();
}

static uint8_t radio_state(void)
{
    gateway.state = radio_read_reg(REG_STATE) >> 1;
    return gateway.state;
}

static uint8_t wait_state(uint8_t state)
{
    uint8_t start = now_ms();
    do {
        if (radio_state() == state) {
            return 1;
        }
    } while ((uint8_t)(now_ms() - start) < 25u);
    return 0;
}

static uint16_t radio_events(void)
{
    uint8_t status[4];
    radio_read(REG_IRQ, status, sizeof(status));
    return ((uint16_t)status[2] << 8) | status[3];
}

static uint8_t arm_radio(void)
{
    if (radio_state() == STATE_RX) {
        radio_command(CMD_ABORT);
    }
    if (!wait_state(STATE_READY)) {
        return 0;
    }
    radio_command(CMD_FLUSH_RX);
    radio_events();
    radio_command(CMD_RX);
    return wait_state(STATE_RX);
}

struct radio_setting {
    uint8_t address;
    uint8_t value;
};

/* 26 MHz XO. Start from the synthesizer settings measured on the test board:
 * 868.950005 MHz (SYNT=0x1910DC9, WCP=0, BS=1).
 * 2-FSK, 99.976 kchip/s, deviation 50.781 kHz, RX bandwidth 325.4 kHz.
 * Format A uses software CRC; the packet handler decodes T1 3-out-of-6. */
static const struct radio_setting t1_profile[] = {
    {0x07, 0xA3}, {0x0D, 0xA3},             /* Analog/digital IF offset */
    {0x08, 0x0C}, {0x09, 0x88}, {0x0A, 0x6E}, {0x0B, 0x49},
    {0x1A, 0xF8}, {0x1B, 0x0B},             /* Rate and modulation */
    {0x1C, 0x70},                           /* Deviation; CHFLT 0x1D from tune */
    {0x30, 0x00}, {0x31, 0x87}, {0x32, 0x00}, {0x33, 0x00},
    {0x34, (uint8_t)(WMBUS_A_MAX_WIRE >> 8)},
    {0x35, (uint8_t)WMBUS_A_MAX_WIRE},       /* Fixed upper bound; L ends short frames */
    {0x3B, 0x00}, {0x3C, 0x00}, {0x3D, 0x06},  /* T1 / T2 meter output */
    {0x4F, 0x00}, {0x50, 0x00}, {0x51, 0x00}, {0x52, 0x00},
    {0x54, 0x00}                            /* Infinite RX search timeout */
};

static uint8_t radio_init(void)
{
    PD_ODR |= RADIO_SDN;
    delay_ms(5);
    PD_ODR &= (uint8_t)~RADIO_SDN;
    delay_ms(20);
    gateway.radio_part = radio_read_reg(0xF0);
    gateway.radio_version = radio_read_reg(0xF1);
    if (gateway.radio_part != 0x01u || gateway.radio_version != 0x30u) {
        return ST_BAD_ID;
    }

    gateway.detail = 1;
    if (!wait_state(STATE_READY)) {
        return ST_CLOCK_ERROR;
    }
    gateway.detail = 2;
    radio_command(CMD_STANDBY);
    if (!wait_state(STATE_STANDBY)) {
        return ST_CLOCK_ERROR;
    }
    radio_update(0xB4, 0, 0x08);             /* Single-frequency XO, no digital divider */
    gateway.detail = 3;
    radio_command(CMD_READY);
    if (!wait_state(STATE_READY)) {
        return ST_CLOCK_ERROR;
    }
    gateway.detail = 0;
    radio_update(0x01, 0, 0x40);             /* 26 MHz reference selection */
    radio_update(0x9E, 0x84, 0x02);          /* No REFDIV; select high VCO */
    radio_update(0x9F, 0, 0x80);             /* ES0198, split time 3.47 ns */
    radio_update(0xA3, 0x02, 0);             /* ST driver, second-order demodulator */
    radio_update(0x1E, 0, 0x80);             /* Freeze AFC at sync */
    radio_update(0x27, 0, 0x10);             /* Gate FIFO with carrier sense in wM-Bus mode */
    for (uint8_t i = 0; i < sizeof(t1_profile) / sizeof(t1_profile[0]); ++i) {
        radio_write(t1_profile[i].address, t1_profile[i].value);
    }
    for (uint8_t i = 0; i < sizeof(t1_profile) / sizeof(t1_profile[0]); ++i) {
        if (radio_read_reg(t1_profile[i].address) != t1_profile[i].value) {
            gateway.detail = t1_profile[i].address;
            return ST_REGISTER_ERROR;
        }
    }
    radio_write(0x1D, tune.chflt);
    radio_write(0x3A, tune.qi);
    radio_write(0x22, tune.rssi_th);
    if (radio_read_reg(0x1D) != tune.chflt || radio_read_reg(0x3A) != tune.qi ||
        radio_read_reg(0x22) != tune.rssi_th) {
        gateway.detail = 0x3A;
        return ST_REGISTER_ERROR;
    }

    /* ES0198 section 1.1: calibrate in RX lock and reuse the word for RX. */
    uint8_t vco_current = radio_read_reg(0xA1);
    radio_write(0xA1, 0x25);
    radio_update(0x50, 0, 0x02);
    gateway.detail = 4;
    radio_command(CMD_LOCKRX);
    if (!wait_state(STATE_LOCK)) {
        return ST_VCO_ERROR;
    }
    radio_update(0x6F, 0x7F, radio_read_reg(0xE5) & 0x7Fu);
    gateway.detail = 5;
    radio_command(CMD_READY);
    if (!wait_state(STATE_READY)) {
        return ST_VCO_ERROR;
    }
    gateway.detail = 0;
    radio_update(0x50, 0x02, 0);
    radio_write(0xA1, vco_current);
    return arm_radio() ? ST_RX : ST_RX_ERROR;
}

static void publish(uint16_t length, uint8_t rssi)
{
    volatile struct gateway_slot *slot = &gateway.slots[next_slot];
    slot->valid = 0;
    ++sequence;
    slot->seq_hi = (uint8_t)(sequence >> 8);
    slot->seq_lo = (uint8_t)sequence;
    slot->rssi = rssi;
    for (uint16_t i = 0; i < length; ++i) {
        slot->telegram[i] = telegram[i];
    }
    slot->valid = SLOT_VALID;
    next_slot = (next_slot + 1u) % SLOT_COUNT;
    ++gateway.good;
}

static void receive_one(void)
{
    uint16_t received = 0;
    uint16_t expected = 0;
    uint8_t active = 0;
    uint8_t start = now_ms();
    uint8_t rssi = 0;
    uint16_t block_end = 12;   /* wire offset after the CRC of the next block */
    uint16_t data_left = 0;    /* data bytes after the next block */
    uint8_t block_size = 10;
    for (;;) {
        if (tune.apply == TUNE_APPLY) {
            break;
        }
        uint16_t event = radio_events();
        uint8_t available = radio_read_reg(REG_RX_COUNT) & 0x7Fu;
        if (available > diag.max_available) {
            diag.max_available = available;
        }
        if (available > 96u || (event & IRQ_FIFO_ERROR)) {
            ++gateway.incomplete;
            ++diag.overflow;
            break;
        }
        if (event & IRQ_DISCARDED) {
            ++gateway.incomplete;
            ++diag.discarded;
            break;
        }
        if (!active && ((event & IRQ_SYNC) || available != 0u)) {
            ++gateway.syncs;
            rssi = radio_read_reg(REG_RSSI);
            ++diag.syncs;
            ++diag.sync_rssi[rssi_bucket(rssi)];
            active = 1;
            start = now_ms();
        }

        if (available != 0u) {
            if (received == 0u) {
                radio_read(REG_FIFO, wire, 1);
                received = 1;
                --available;
                expected = wmbus_a_wire_length(wire[0]);
                if (expected == 0u) {
                    ++gateway.invalid;
                    ++diag.len_bad;
                    break;
                }
                data_left = (uint16_t)wire[0] + 1u - 10u;
            }
            if (available > expected - received) {
                available = (uint8_t)(expected - received);
            }
            if (available != 0u) {
                radio_read(REG_FIFO, wire + received, available);
                received += available;
            }
            /* A false sync on noise gives a random L field and holds the
             * receiver up to ~30 ms. The first block CRC fails after 12 bytes. */
            while (tune.early_crc && block_size != 0u && received >= block_end) {
                if (!wmbus_a_block_ok(wire + (block_end - block_size - 2u), block_size)) {
                    break;
                }
                block_size = data_left < 16u ? (uint8_t)data_left : 16u;
                data_left -= block_size;
                block_end += block_size + 2u;
            }
            if (tune.early_crc && block_size != 0u && received >= block_end) {
                ++gateway.invalid;
                ++diag.crc_bad;
                ++diag.early_abort;
                break;
            }
            if (received == expected) {
                uint16_t length = wmbus_a_strip_crc(wire, received, telegram);
                if (length != 0u) {
                    publish(length, rssi);
                    ++diag.good;
                    ++diag.good_rssi[rssi_bucket(rssi)];
                } else {
                    ++gateway.invalid;
                    ++diag.crc_bad;
                }
                break;
            }
        }

        if ((event & IRQ_DONE) || radio_state() == STATE_READY) {
            ++gateway.incomplete;
            ++diag.ready_end;
            break;
        }
        if (active && (uint8_t)(now_ms() - start) >= 55u) {
            ++gateway.incomplete;
            ++diag.timeout;
            break;
        }
    }
    if (!arm_radio()) {
        gateway.status = ST_RX_ERROR;
    }
}

void unused_i2c_interrupt(void) __interrupt(29)
{
    for (;;) {
    }
}

void main(void)
{
    CLK_DIVR = 0;
    CLK_PCKENR1 |= 0x14;                     /* PCKEN14 SPI1 and PCKEN12 TIM4 */
    TIM4_PSCR = 7;                           /* 16 MHz / 128 / 125 = 1 kHz */
    TIM4_ARR = 124;
    TIM4_EGR = 1;
    TIM4_SR1 = 0;
    TIM4_CR1 = 1;

    gateway.status = ST_STARTING;
    gateway.version = 1;
    gateway.radio_part = 0;
    gateway.radio_version = 0;
    gateway.syncs = 0;
    gateway.good = 0;
    gateway.invalid = 0;
    gateway.incomplete = 0;
    gateway.recoveries = 0;
    gateway.state = 0;
    gateway.detail = 0;
    gateway.reserved = 0;
    for (uint8_t i = 0; i < SLOT_COUNT; ++i) {
        gateway.slots[i].valid = 0;
    }
    for (uint8_t i = 0; i < sizeof(diag); ++i) {
        ((volatile uint8_t *)&diag)[i] = 0;
    }
    diag.magic[0] = 'D';
    diag.magic[1] = 'G';
    tune.apply = 0;
    /* Bench test, 10 min per point:
     * reset QI 0x02 gave ~50 false syncs/s and 11 good telegrams; PQI_TH 6
     * (24 bit inversions) + SQI gave 23 syncs and 22 good. 225 kHz gave 14. */
    tune.qi = 0x1B;                          /* PQI_TH 6, PQI_EN, SQI_EN, SQI_TH 0 */
    tune.chflt = 0x61;                       /* 325.4 kHz */
    tune.rssi_th = 0x24;                     /* reset value, -112 dBm */
    tune.early_crc = 1;
    tune.reserved = 0;
    tune.magic[0] = 'T';
    tune.magic[1] = 'N';
    gateway.magic[0] = 'A';
    gateway.magic[1] = 'P';
    gateway.magic[2] = 'G';
    gateway.magic[3] = 'W';

    PB_ODR = SPI_CS;
    PB_CR1 = SPI_CS | SPI_SCK | SPI_MOSI;
    PB_DDR = SPI_CS | SPI_SCK | SPI_MOSI;
    SPI1_CR2 = 0x03;                        /* Software NSS, internal NSS high */
    SPI1_CR1 = 0x6C;                        /* Master, mode 0, MSB first, 250 kHz */
    PD_ODR |= RADIO_SDN;
    PD_CR1 |= RADIO_SDN;
    PD_DDR |= RADIO_SDN;

    for (;;) {
        gateway.detail = 0;
        gateway.status = radio_init();
        while (gateway.status == ST_RX && tune.apply != TUNE_APPLY) {
            receive_one();
        }
        PD_ODR |= RADIO_SDN;
        if (tune.apply == TUNE_APPLY) {
            for (uint8_t i = 2; i < sizeof(diag); ++i) {
                ((volatile uint8_t *)&diag)[i] = 0;
            }
            tune.apply = 0;
            continue;
        }
        ++gateway.recoveries;
        delay_ms(250);
    }
}
