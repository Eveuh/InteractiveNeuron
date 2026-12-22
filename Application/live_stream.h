/**
 * @file live_stream.h
 * @brief nonblocking live uart transmission
 */

#ifndef LIVE_STREAM_H
#define LIVE_STREAM_H

#include <stdbool.h>
#include <stdint.h>

// enable uart interrupts for live transmission
void live_stream_begin(void);
// copy + submit one row if uart is ready (false if busy)
bool live_stream_send(const char *line, uint16_t length);
// finish within 100ms or abort (then disable uart interrupt)
bool live_stream_finish(void);

#endif
