#ifndef _TEXT_INPUT_H_
#define _TEXT_INPUT_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

// Touch keyboard. It types into "buf", which holds "maxLen" characters plus the final zero and may already contain text.
// "hidden" shows stars and adds a Show/Hide key.
// It returns "true" on OK. On Cancel, or if another screen takes over, it clears "buf" and returns "false"
bool textInput(const char * title, char * buf, uint8_t maxLen, bool hidden);

// for tests: the characters on one page (0 abc, 1 ABC, 2 numbers, 3 symbols), without Space
#define TEXT_INPUT_PAGES 4
void textInputPageChars(uint8_t page, char * chars);

#ifdef __cplusplus
}
#endif

#endif
