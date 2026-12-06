CC ?= gcc
CFLAGS = -std=c99 -Wall -Wextra -Werror -O2 -Ifirmware/include
SDCC ?= sdcc
GATEWAY_HEX = build/stm8l052c6-wmbus-gateway.hex
GATEWAY_OBJ = build/stm8_wmbus_gateway.rel build/wmbus_format_a.rel
.DELETE_ON_ERROR:
.PHONY: test-wmbus gateway clean

test-wmbus:
	mkdir -p build
	$(CC) $(CFLAGS) firmware/src/wmbus_format_a.c firmware/tests/test_wmbus_format_a.c -o build/wmbus_test
	./build/wmbus_test

gateway: $(GATEWAY_HEX)

$(GATEWAY_OBJ): build/%.rel: firmware/src/%.c firmware/include/wmbus_format_a.h firmware/Makefile
	mkdir -p $(@D)
	$(SDCC) -mstm8 --std-c99 --opt-code-speed -Ifirmware/include -c -o $@ $<

$(GATEWAY_HEX): $(GATEWAY_OBJ)
	$(SDCC) -mstm8 --out-fmt-ihx --code-loc 0x8000 --code-size 0x8000 \
		--data-loc 0x0001 --stack-loc 0x03ff -o $@ $(GATEWAY_OBJ)

clean:
	rm -rf build
# No flash target by design: flashing is a manual step (docs/en/hardware.md).
