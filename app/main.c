#include "sys.h"
#include "data.h"
#include "sysfunc.h"

/*******************************************************************************
 * Name        : main
 * Descript    : 主函数
 * Input       : no
 * Output      : no
 * Note        : 完成系统时钟、OS、同步对象、任务和串口初始化后启动调度器
 *******************************************************************************/
int main()
{
    sys_stm32_clock_init(336, 8, 2, 7);     /* 168MHz */
    led_init();
    OSInit();

    App_SyncCreate();
    App_TaskCreate();

    usart_init(84, 115200);
    OS_CPU_SysTickInit(SystemCoreClock / OS_TICKS_PER_SEC);
    OSStart();

}
