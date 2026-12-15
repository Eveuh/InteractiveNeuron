#ifndef LIVE_STREAM_H
#define LIVE_STREAM_H

#include <stdbool.h>
#include <stdint.h>

void live_stream_begin(void);
bool live_stream_send(const char *line, uint16_t length);
bool live_stream_finish(void);

#endif
