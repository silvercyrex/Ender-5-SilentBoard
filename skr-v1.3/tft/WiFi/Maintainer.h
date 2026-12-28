#ifndef _MAINTAINER_H_
#define _MAINTAINER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

// Technical menus call this first and return if it is "false". It then shows a question,
// and "Continue" opens the menu. The answer counts until a normal menu is open again
bool maintainerAllowed(void (* menu)(void));

bool maintainerIsOpen(void);  // "true" from the answer until a normal menu is open again

void maintainerLoop(void);  // called in loopBackEnd()

#ifdef __cplusplus
}
#endif

#endif
