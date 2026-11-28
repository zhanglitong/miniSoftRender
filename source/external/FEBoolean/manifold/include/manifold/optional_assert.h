#pragma     once

#ifndef     DEBUG_ASSERT
    #define DEBUG_ASSERT(condition, EX, msg)
#endif

#ifndef     ASSERT
    #define ASSERT(condition, EX)
#endif 

#ifndef     PRINT
    #define PRINT(msg)
#endif 

#ifndef     TracyFreeS
    #define TracyFreeS(ptr, n)
#endif 

#ifndef     TracyAllocS
    #define TracyAllocS(ptr, size, n)
#endif 

#ifndef     FrameMarkStart
    #define FrameMarkStart(x)
    #define FrameMarkEnd(x)
#endif 

#ifndef     ZoneScoped
    #define ZoneScoped
    #define ZoneScopedN(name)
#endif 