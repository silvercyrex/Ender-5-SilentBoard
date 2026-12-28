// BTT's small printf, one of its names clashes with the PC library
#include <stdio.h>
#define _vsnprintf btt_vsnprintf
#include "printf/printf.c"
