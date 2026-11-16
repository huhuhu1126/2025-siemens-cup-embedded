/*------------------------------------------------------------------------*/
/* Unicode support functions for FatFs LFN                               */
/*------------------------------------------------------------------------*/

#include "ff.h"

#if _USE_LFN

/* Unicode to OEM code conversion */
WCHAR ff_convert (
    WCHAR src,  /* Character code to be converted */
    UINT  dir   /* 0: Unicode to OEMCP, 1: OEMCP to Unicode */
)
{
    if (src < 0x80) {   /* ASCII */
        return src;
    }
    
    /* For simplicity, just return the character as-is for non-ASCII */
    /* This allows basic LFN support without full Unicode conversion */
    return src;
}

/* Unicode upper case conversion */
WCHAR ff_wtoupper (
    WCHAR chr   /* Input character */
)
{
    /* Basic ASCII upper case conversion */
    if (chr >= 'a' && chr <= 'z') {
        return chr - 0x20;
    }
    
    /* For non-ASCII characters, return as-is */
    return chr;
}

#endif /* _USE_LFN */
