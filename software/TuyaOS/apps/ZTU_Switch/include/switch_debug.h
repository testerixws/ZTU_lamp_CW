#ifndef ZTU_SWITCH_DEBUG_H
#define ZTU_SWITCH_DEBUG_H

#ifdef SWITCH_DEBUG
#include "tlPrintf.h"
void switch_trace(const char *format, int a, int b);
void switch_trace_service(void);
#define SWITCH_TRACE(fmt,a,b) switch_trace(fmt,(int)(a),(int)(b))
#define SWITCH_LOG(...) Tl_printf(__VA_ARGS__)
#else
#define SWITCH_TRACE(fmt,a,b) ((void)0)
#define SWITCH_LOG(...) ((void)0)
#endif

#endif
