/* Host test: block CRC check used for the early abort in receive_one. */
#include <assert.h>
#include <stdio.h>
#include "wmbus_format_a.h"

int main(void)
{
    /* First block of a Format A frame: L C M M A A A A V T + CRC.
     * CRC EN 13757-4 (poly 0x3D65, inverted) = 0x4A6E, computed independently
     * in Python. Apator header (M = 0x0601), example ID 12345678. */
    uint8_t block[12] = {0x6e, 0x44, 0x01, 0x06, 0x78, 0x56, 0x34, 0x12, 0x05, 0x07, 0, 0};
    const uint16_t expected_crc = 0x4A6Eu;
    block[10] = (uint8_t)(expected_crc >> 8);
    block[11] = (uint8_t)expected_crc;
    assert(wmbus_a_block_ok(block, 10));
    block[3] ^= 0x01;
    assert(!wmbus_a_block_ok(block, 10));
    puts("PASS wmbus_a_block_ok");
    return 0;
}
