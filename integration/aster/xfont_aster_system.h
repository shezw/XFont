/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_ASTER_SYSTEM_H
#define XFONT_ASTER_SYSTEM_H
#include "aster/view.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Pass only a name already authorized by the host, inside its local resolver.
 * On success pass the stream to Aster or invoke close once. */
AsterStatus xf_aster_system_stream(AsterStringView name, AsterFontStream *out);

#ifdef __cplusplus
}
#endif
#endif
