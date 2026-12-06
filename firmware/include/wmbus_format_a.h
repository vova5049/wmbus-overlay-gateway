#ifndef WMBUS_FORMAT_A_H
#define WMBUS_FORMAT_A_H

#include <stdint.h>

#define WMBUS_A_MAX_DATA 256u
#define WMBUS_A_MAX_WIRE 290u

uint16_t wmbus_a_wire_length(uint8_t l_field);
uint8_t wmbus_a_block_ok(const uint8_t *block, uint8_t size);
uint16_t wmbus_a_strip_crc(const uint8_t *wire, uint16_t wire_length,
                           volatile uint8_t *telegram);

#endif
