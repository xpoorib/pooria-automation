/* Minimal PNG encoder: Sub filter + fixed-Huffman DEFLATE with run matches.
 * Lossless, dependency-free, and compact for desktop screenshots. */
#include "pa.h"

typedef struct { Buf b; uint32_t acc; int bits; } Bits;

static void put_bits(Bits *z, uint32_t v, int n) {
  z->acc |= v << z->bits;
  z->bits += n;
  while (z->bits >= 8) { buf_putc(&z->b, (char)(z->acc & 255)); z->acc >>= 8; z->bits -= 8; }
}
static void put_huff(Bits *z, uint32_t code, int n) { /* Huffman codes are MSB first */
  uint32_t r = 0;
  for (int i = 0; i < n; i++) r |= ((code >> i) & 1u) << (n - 1 - i);
  put_bits(z, r, n);
}
static void put_sym(Bits *z, int s) {
  if (s < 144) put_huff(z, 0x30u + (uint32_t)s, 8);
  else if (s < 256) put_huff(z, 0x190u + (uint32_t)(s - 144), 9);
  else if (s < 280) put_huff(z, (uint32_t)(s - 256), 7);
  else put_huff(z, 0xC0u + (uint32_t)(s - 280), 8);
}
static void put_run(Bits *z, int len, int dist_code) {
  static const int base[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
  static const int extra[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
  int i = 28;
  while (base[i] > len) i--;
  put_sym(z, 257 + i);
  put_bits(z, (uint32_t)(len - base[i]), extra[i]);
  put_huff(z, (uint32_t)dist_code, 5);
}
static void be32(Buf *b, uint32_t v) {
  for (int i = 24; i >= 0; i -= 8) buf_putc(b, (char)(v >> i & 255));
}
static void chunk(FILE *f, const char *type, const Buf *data) {
  Buf c;
  buf_init(&c);
  buf_write(&c, type, 4);
  if (data) buf_write(&c, data->data, data->len);
  Buf head;
  buf_init(&head);
  be32(&head, (uint32_t)(c.len - 4));
  fwrite(head.data, 1, 4, f);
  fwrite(c.data, 1, c.len, f);
  head.len = 0;
  be32(&head, por_crc32((const uint8_t *)c.data, c.len));
  fwrite(head.data, 1, 4, f);
  buf_free(&head);
  buf_free(&c);
}

int pa_png_write(const char *path, int w, int h, const uint8_t *rgb, char *err, size_t n) {
  if (w <= 0 || h <= 0) { snprintf(err, n, "empty image"); return -1; }
  FILE *f = fopen(path, "wb");
  if (!f) { snprintf(err, n, "cannot write '%s'", path); return -1; }
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
  Buf hd;
  buf_init(&hd);
  be32(&hd, (uint32_t)w);
  be32(&hd, (uint32_t)h);
  buf_write(&hd, "\x08\x02\x00\x00\x00", 5);
  chunk(f, "IHDR", &hd);
  buf_free(&hd);

  size_t row = (size_t)w * 3, total = (row + 1) * (size_t)h;
  uint8_t *raw = por_alloc(total);
  for (int y = 0; y < h; y++) {
    uint8_t *d = raw + (row + 1) * (size_t)y;
    const uint8_t *s = rgb + row * (size_t)y;
    d[0] = 1; /* Sub */
    for (size_t i = 0; i < row; i++) d[i + 1] = (uint8_t)(s[i] - (i >= 3 ? s[i - 3] : 0));
  }
  Bits z;
  memset(&z, 0, sizeof z);
  buf_init(&z.b);
  buf_write(&z.b, "\x78\x01", 2);
  put_bits(&z, 1, 1); /* final block */
  put_bits(&z, 1, 2); /* fixed Huffman */
  for (size_t i = 0; i < total;) {
    /* match against distance 1 (code 0) or 3 (code 2): runs and flat RGB */
    int best = 0, code = 0;
    for (int k = 0; k < 2; k++) {
      size_t dist = k ? 3 : 1;
      if (i < dist) continue;
      int len = 0;
      while (len < 258 && i + (size_t)len < total && raw[i + (size_t)len] == raw[i + (size_t)len - dist]) len++;
      if (len > best) { best = len; code = k ? 2 : 0; }
    }
    if (best >= 3) { put_run(&z, best, code); i += (size_t)best; }
    else put_sym(&z, raw[i++]);
  }
  put_sym(&z, 256);
  if (z.bits) put_bits(&z, 0, 8 - z.bits);
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < total; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
  be32(&z.b, b << 16 | a);
  chunk(f, "IDAT", &z.b);
  chunk(f, "IEND", NULL);
  buf_free(&z.b);
  free(raw);
  int bad = ferror(f);
  if (fclose(f) != 0 || bad) { snprintf(err, n, "cannot write '%s'", path); return -1; }
  return 0;
}
