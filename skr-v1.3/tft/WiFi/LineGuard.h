#ifndef _LINE_GUARD_H_
#define _LINE_GUARD_H_

#include <stdbool.h>

// Lines to the printer that get lost. Each line goes out with a number and a sum ("N12 G28*18"). So Marlin refuses a damaged
// one, asks for one that is missing ("Resend: 12") and leaves out one that it has already. See design/parts/8.md, 8.10

void lineSend(char * gcode, bool hadNumber);              // hadNumber: the file or the host had numbered it, a sum is at its end
bool lineAnswer(char * line);                             // every line of the printer, first of all. true: nobody else needs it
void lineTask(void);                                      // asks the printer when an "ok" does not come
bool lineRepairs(void);                                   // nothing new may go out now
bool lineDead(void);                                      // no way to the printer or back, for 15 s
void lineForget(bool (* keep)(const char * gcode));       // Stop: the lines on the way are not sent again. NULL: all
void lineReset(void);                                     // the printer has started again
void lineHeatersOff(void);                                // blindly at once, and again when the printer answers. Empties the queue

#endif
