// Local rebuild of the runtime stub with vkFreeCommandBuffers added
#include <stdint.h>

void* vkGetInstanceProcAddr(void* a, const char* b) { (void)a; (void)b; return 0; }
void* vkGetDeviceProcAddr(void* a, const char* b) { (void)a; (void)b; return 0; }
void* vkFreeCommandBuffers(void* a, void* b, uint32_t c, void* d) { (void)a;(void)b;(void)c;(void)d; return 0; }
