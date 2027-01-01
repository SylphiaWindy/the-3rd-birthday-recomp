/* sceUtilityOsk: none of the supported releases uses the PSP's on-screen keyboard; if one did, the
 * text that was there stays (as if the player cancelled). */
#include <wchar.h>
int sr_osk_input(const wchar_t *desc, const wchar_t *initial, wchar_t *out, int cap) { (void)desc; (void)initial; (void)out; (void)cap; return 0; }
