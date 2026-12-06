#include "wmbus_format_a.h"

uint16_t wmbus_a_wire_length(uint8_t l_field)
{
    uint16_t length = (uint16_t)l_field + 1u;
    if (length < 10u) {
        return 0;
    }
    return length + 2u + 2u * ((length - 10u + 15u) / 16u);
}

static uint16_t block_crc(const uint8_t *data, uint8_t size)
{
    uint16_t crc = 0;
    while (size-- != 0u) {
        crc ^= (uint16_t)*data++ << 8;
        for (uint8_t bit = 0; bit < 8; ++bit) {
            uint16_t poly = (crc & 0x8000u) ? 0x3D65u : 0u;
            crc = (crc << 1) ^ poly;
        }
    }
    return (uint16_t)~crc;
}

uint8_t wmbus_a_block_ok(const uint8_t *block, uint8_t size)
{
    uint16_t expected = ((uint16_t)block[size] << 8) | block[size + 1u];
    return block_crc(block, size) == expected;
}

uint16_t wmbus_a_strip_crc(const uint8_t *wire, uint16_t wire_length,
                           volatile uint8_t *telegram)
{
    if (wire_length < 12u || wire_length != wmbus_a_wire_length(wire[0])) {
        return 0;
    }

    uint16_t length = (uint16_t)wire[0] + 1u;
    uint16_t left = length;
    uint8_t block = 10;
    while (left != 0u) {
        uint16_t expected = ((uint16_t)wire[block] << 8) | wire[block + 1u];
        if (block_crc(wire, block) != expected) {
            return 0;
        }
        for (uint8_t i = 0; i < block; ++i) {
            *telegram++ = wire[i];
        }
        wire += block + 2u;
        left -= block;
        block = left < 16u ? (uint8_t)left : 16u;
    }
    return length;
}
