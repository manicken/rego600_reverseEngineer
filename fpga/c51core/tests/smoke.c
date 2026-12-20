// C-program kompilerat med SDCC: 16/32-bitars aritmetik, sortering, CRC
#include <stdint.h>
__xdata __at(0x0000) volatile uint8_t res[16];
__xdata __at(0x0100) uint16_t v[40];
static uint16_t crc(uint16_t c, uint8_t d) { uint8_t i; c ^= (uint16_t)d << 8;
  for (i = 0; i < 8; i++) c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1; return c; }
void main(void) {
  uint8_t i, j; uint16_t c = 0xFFFF; uint32_t x = 12345; const char *s = "123456789";
  while (*s) c = crc(c, *s++);
  res[0] = c >> 8; res[1] = c;                         // 29 B1
  for (i = 0; i < 40; i++) { x = x * 1103515245UL + 12345; v[i] = x >> 16; }
  for (i = 0; i < 39; i++) for (j = 0; j < 39 - i; j++)
    if (v[j] > v[j + 1]) { uint16_t t = v[j]; v[j] = v[j + 1]; v[j + 1] = t; }
  res[2] = 1; for (i = 0; i < 39; i++) if (v[i] > v[i + 1]) res[2] = 0;   // 1
  x = 1000000007UL / 12345; res[3] = x >> 16; res[4] = x >> 8; res[5] = x; // 81004 = 01 3C 6C
  x = 1000000007UL % 12345; res[6] = x >> 8; res[7] = x;                   // 5627  = 15 FB
  res[8] = 0x5A; while (1);
}
