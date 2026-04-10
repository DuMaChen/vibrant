//#include "nav_waiter.h"
//#include <string.h>

//extern uint32_t nowtime;


//// 简易线性同余伪随机数生成器 (LCG)
//static uint32_t g_rand_state = 0x5A5A;
//static void nav_waiter_srand(uint32_t seed) 
//{ 
//	  g_rand_state = seed; 
//}
//static uint32_t nav_waiter_rand(void) {
//    g_rand_state = g_rand_state * 1103515245UL + 12345UL;
//    return (g_rand_state >> 16) & 0x7FFF;
//}

//static NavWaitCondition_t g_waiters[MAX_NAV_WAITERS];

//void nav_waiter_init(void) {
//    memset(g_waiters, 0, sizeof(g_waiters));
//    /* 建议用芯片UID或MAC低16位初始化随机种子，避免多设备上电同步 */
//    nav_waiter_srand(0xDEADBEEF ^ nowtime); 
//}

//int8_t nav_waiter_register(uint32_t nav_interval_ms, uint32_t max_backoff_ms, void *ctx, void (*cb)(void *)) {
//    if (!cb || max_backoff_ms > 1000) return -1; /* 退避建议≤1s */

//    for (uint8_t i = 0; i < MAX_NAV_WAITERS; i++) {
//        if (!g_waiters[i].is_active) {
//            g_waiters[i].is_active      = 1;
//            g_waiters[i].backoff_ticks  = nav_waiter_rand() % (max_backoff_ms + 1);
//            /* 计算绝对触发时刻（无符号加法天然防溢出） */
//            g_waiters[i].trigger_tick   = nowtime + nav_interval_ms + g_waiters[i].backoff_ticks;
//            g_waiters[i].ctx            = ctx;
//            g_waiters[i].callback       = cb;
//            return i; /* 返回槽位索引 */
//        }
//    }
//    return -2; /* 池满，拒绝注册 */
//}

//void nav_waiter_process(void) {
//    uint32_t now = nowtime;
//    for (uint8_t i = 0; i < MAX_NAV_WAITERS; i++) {
//        if (g_waiters[i].is_active) {
//            /* 溢出安全比较：(now - trigger) >= 0 等效于 now >= trigger，且支持32位翻转 */
//            if ((int32_t)(now - g_waiters[i].trigger_tick) >= 0) {
//                g_waiters[i].is_active = 0;
//                if (g_waiters[i].callback) {
//                    g_waiters[i].callback(g_waiters[i].ctx);
//                }
//            }
//        }
//    }
//}

//void nav_waiter_cancel(uint8_t idx) {
//    if (idx < MAX_NAV_WAITERS) {
//        g_waiters[idx].is_active = 0;
//    }
//}
