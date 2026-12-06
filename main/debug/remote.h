#pragma once
#include <stddef.h>
#include <stdint.h>

/* USB serial remote control (touch/button injection, screenshots) */
void remote_start(void);

/* base64 of n bytes into dst (4 * ceil(n / 3) characters, no terminator); returns the length */
size_t remote_b64(char *dst, const uint8_t *src, size_t n);
