#include "sys.h"
#include "sysfunc.h"

static uint32_t g_fac_us = 0;       /* us 延时系数 */

/* 如果 SYS_SUPPORT_OS 被定义, 说明需要支持 OS。 */
#if SYS_SUPPORT_OS

/* 包含 OS 头文件, uCOS 相关接口会用到。 */
#include "os.h"

/* g_fac_ms 表示 ms 延时换算系数, 在使用 OS 时会用到。 */
static uint16_t g_fac_ms = 0;

/*
 * 当 delay_us / delay_ms 需要支持 OS 时, 需要如下宏和函数配合:
 * 1. delay_osrunning     : 表示 OS 当前是否已经运行
 * 2. delay_ostickspersec : 表示 OS 的时钟节拍频率
 * 3. delay_osintnesting  : 表示 OS 的中断嵌套层数
 *
 * 同时还需要下面 3 个接口:
 * 1. delay_osschedlock   : 锁定调度器, 防止任务切换
 * 2. delay_osschedunlock : 解锁调度器, 恢复任务切换
 * 3. delay_ostimedly     : 调用 OS 提供的延时接口
 *
 * 当前工程适配的是 uCOS-II, 如需移植到其他 OS 可按同样方式处理。
 */

/* 适配 uCOS-II */
#define delay_osrunning     OSRunning           /* OS 是否正在运行: 0 未运行, 1 已运行 */
#define delay_ostickspersec OS_TICKS_PER_SEC    /* OS 时钟节拍频率 */
#define delay_osintnesting  OSIntNesting        /* 中断嵌套层数 */


/*******************************************************************************
 * Name        : delay_osschedlock
 * Descript    : OS 调度锁定函数
 * Input       : no
 * Output      : no
 * Note        : 在使用 uCOS-II 时锁定任务调度, 供 us 级延时期间避免任务切换影响精度
 *******************************************************************************/
void delay_osschedlock(void)
{
    OSSchedLock();                      /* uCOS-II 方式: 锁定调度器 */
}

/*******************************************************************************
 * Name        : delay_osschedunlock
 * Descript    : OS 调度解锁函数
 * Input       : no
 * Output      : no
 * Note        : 在使用 uCOS-II 时恢复任务调度, 与 delay_osschedlock 配套使用
 *******************************************************************************/
void delay_osschedunlock(void)
{
    OSSchedUnlock();                    /* uCOS-II 方式: 解锁调度器 */
}

/*******************************************************************************
 * Name        : delay_ostimedly
 * Descript    : OS 节拍延时函数
 * Input       : ticks: 延时节拍数
 * Output      : no
 * Note        : 调用 uCOS-II 的延时接口按系统节拍挂起当前任务
 *******************************************************************************/
void delay_ostimedly(uint32_t ticks)
{
    OSTimeDly(ticks);                               /* uCOS-II 延时 */
}

#endif

/*******************************************************************************
 * Name        : delay_init
 * Descript    : 延时模块初始化函数
 * Input       : sysclk: 系统时钟频率, 即 CPU 频率 HCLK, 单位 MHz
 * Output      : no
 * Note        : 初始化 SysTick 及 us/ms 延时换算参数; 在启用 OS 时同时配置节拍中断重装值
 *******************************************************************************/
void delay_init(uint16_t sysclk)
{
#if SYS_SUPPORT_OS                          /* 如果需要支持 OS */
    uint32_t reload;
#endif
    SysTick->CTRL |= (1 << 2);              /* SysTick 使用内部时钟源 HCLK */
    g_fac_us = sysclk;                      /* us 延时系数 */
    SysTick->CTRL |= 1 << 0;                /* 使能 SysTick */
    SysTick->LOAD = 0X0FFFFFFF;             /* SysTick 为 24 位计数器, 先设置最大重装值 */
#if SYS_SUPPORT_OS                          /* 如果需要支持 OS */
    reload = sysclk;                        /* 每秒的计数次数, 单位 MHz */
    reload *= 1000000 / delay_ostickspersec;/* 根据 OS 节拍频率计算重装值 */
    g_fac_ms = 1000 / delay_ostickspersec;  /* OS 延时的最小时间单位 */
    SysTick->CTRL |= 1 << 1;                /* 使能 SysTick 中断 */
    SysTick->LOAD = reload;                 /* 每 1/delay_ostickspersec 秒中断一次 */
#endif
}


/*******************************************************************************
 * Name        : delay_us
 * Descript    : 微秒延时函数
 * Input       : nus: 需要延时的 us 数
 * Output      : no
 * Note        : 通过轮询 SysTick 计数器实现阻塞式微秒级延时; 无论是否使用 OS 都采用查询方式实现
 *******************************************************************************/
void delay_us(uint32_t nus)
{
    uint32_t ticks;
    uint32_t told, tnow, tcnt = 0;
    uint32_t reload = SysTick->LOAD;        /* 读取 LOAD 寄存器的值 */
    ticks = nus * g_fac_us;                 /* 需要的节拍数 */
    
#if SYS_SUPPORT_OS                          /* 如果需要支持 OS */
    delay_osschedlock();                    /* 锁定 OS 调度, 提高延时精度 */
#endif

    told = SysTick->VAL;                    /* 获取当前计数值 */
    while (1)
    {
        tnow = SysTick->VAL;
        if (tnow != told)
        {
            if (tnow < told)
            {
                tcnt += told - tnow;        /* SysTick 递减计数, 直接累加差值 */
            }
            else
            {
                tcnt += reload - tnow + told;/* 处理计数器回绕 */
            }
            told = tnow;
            if (tcnt >= ticks)
            {
                break;                      /* 达到所需延时时间后退出 */
            }
        }
    }

#if SYS_SUPPORT_OS                          /* 如果需要支持 OS */
    delay_osschedunlock();                  /* 恢复 OS 调度 */
#endif 

}

/*******************************************************************************
 * Name        : delay_ms
 * Descript    : 毫秒延时函数
 * Input       : nms: 需要延时的 ms 数
 * Output      : no
 * Note        : 优先使用 OS 延时释放 CPU, 剩余不足一个节拍的部分再用 us 延时补齐
 *******************************************************************************/
void delay_ms(uint16_t nms)
{
    
#if SYS_SUPPORT_OS  /* 如果需要支持 OS, 则优先使用 OS 延时释放 CPU */
    if (delay_osrunning && delay_osintnesting == 0)     /* OS 已运行且当前不在中断中 */
    {
        if (nms >= g_fac_ms)                            /* 延时时间大于 OS 最小时基 */
        {
            delay_ostimedly(nms / g_fac_ms);            /* 使用 OS 延时 */
        }

        nms %= g_fac_ms;                                /* 剩余不足一个节拍的部分继续用 us 延时 */
    }
#endif

    delay_us((uint32_t)(nms * 1000));                   /* 普通方式延时 */
}
