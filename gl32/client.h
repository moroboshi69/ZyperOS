/* What the 32-bit side's own files use of each other */
#ifndef GL32_CLIENT_H
#define GL32_CLIENT_H

int  gl32_connect(void);
void gl32_fail(GLenum error);
uint32_t *gl32_begin(unsigned op, uint64_t bytes, int wait);
const unsigned char *gl32_end(void);
unsigned char *gl32_put(unsigned char *p, const void *data, uint32_t n);

#endif
