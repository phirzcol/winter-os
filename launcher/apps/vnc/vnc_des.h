#pragma once
#include <stdint.h>

/* Standard RFB VNCAuth (RFC 6143 Section 7.2.2):
 * Encrypts 16-byte server challenge in-place using 8-byte password
 * with VNC's reversed-bit-order DES key schedule. */
void vnc_des_auth(uint8_t challenge[16], const char *password);
