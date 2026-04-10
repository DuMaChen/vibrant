//#ifndef NAV_WAITER_H
//#define NAV_WAITER_H

//#include <stdint.h>
//#include <stdbool.h>

///* 最大并发等待任务数，建议 >= 实际STM32节点数 */
//#define MAX_NAV_WAITERS 15

//// 等待条件结构体
//typedef struct {
//    uint8_t  is_active;          /* 1:激活 0:空闲 */
//    uint32_t trigger_tick;       /* 触发时刻（绝对系统滴答） */
//    uint32_t backoff_ticks;      /* 随机退避值(ms) */
//    void    *ctx;                /* 回调上下文（通常指向待发响应数据） */
//    void   (*callback)(void *ctx); /* 触发时执行的回调 */
//} NavWaitCondition_t;

//void nav_waiter_init(void);
//int8_t nav_waiter_register(uint32_t nav_interval_ms, uint32_t max_backoff_ms, void *ctx, void (*cb)(void *));
//void nav_waiter_process(void);
//void nav_waiter_cancel(uint8_t idx);

//#endif /* NAV_WAITER_H */
