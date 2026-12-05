#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
void pro_set_state(const uint8_t buttons[3], const uint8_t sticks[6]);
void pro_input(uint8_t *out, uint8_t id);
bool pro_reply(const uint8_t *data, size_t size, const uint8_t address[6], uint8_t out[51]);
extern uint8_t pro_mode;
void pro_simple_input(uint8_t out[13]);
