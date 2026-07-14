#include "sys.h"
#include "sysfunc.h"

#if defined(__ICCARM__)
#pragma data_alignment=8
#pragma location=".taskstk"
#endif
OS_STK App_MAINTaskStk[APP_TASK_MAIN_STK_SIZE];

#if defined(__ICCARM__)
#pragma data_alignment=8
#pragma location=".taskstk"
#endif
OS_STK App_RXTaskStk[APP_TASK_RX_STK_SIZE];

#if defined(__ICCARM__)
#pragma data_alignment=8
#pragma location=".taskstk"
#endif
OS_STK App_TXTaskStk[APP_TASK_TX_STK_SIZE];

#if defined(__ICCARM__)
#pragma data_alignment=8
#pragma location=".taskstk"
#endif
OS_STK App_DBGCTRLTaskStk[APP_TASK_DBGCTRL_STK_SIZE];

/*******************************************************************************
 * Name        : App_TaskCreate
 * Descript    : 应用任务创建函数
 * Input       : no
 * Output      : no
 * Note        : 创建 MAIN、RX、TX 和 DBGCTRL 四个应用任务
 *******************************************************************************/
void App_TaskCreate(void)
{
	INT8U  os_err;
	
    os_err = OSTaskCreateExt((void (*)(void *))APP_TASK_MAIN,/* 任务入口函数 */
                           (void    *)0,/* 任务参数指针 */
                           (OS_STK  *)&App_MAINTaskStk[APP_TASK_MAIN_STK_SIZE - 1],/* 栈顶指针 */
                           (INT8U    )APP_TASK_MAIN_PRIO,/* 任务优先级 */
                           (INT16U   )APP_TASK_MAIN_PRIO,/* 任务 ID, 这里与优先级相同 */
                           (OS_STK  *)&App_MAINTaskStk[0],/* 栈底指针 */
                           (INT32U   )APP_TASK_MAIN_STK_SIZE,/* 栈大小 */
                           (void    *)0,/* 用户扩展数据 */
                           (INT16U)(OS_TASK_OPT_STK_CHK |
                                    OS_TASK_OPT_STK_CLR));/* 检查并清空任务栈 */

    os_err = OSTaskCreateExt((void (*)(void *))APP_TASK_RX,/* 任务入口函数 */
                           (void    *)0,/* 任务参数指针 */
                           (OS_STK  *)&App_RXTaskStk[APP_TASK_RX_STK_SIZE - 1],/* 栈顶指针 */
                           (INT8U    )APP_TASK_RX_PRIO,/* 任务优先级 */
                           (INT16U   )APP_TASK_RX_PRIO,/* 任务 ID, 这里与优先级相同 */
                           (OS_STK  *)&App_RXTaskStk[0],/* 栈底指针 */
                           (INT32U   )APP_TASK_RX_STK_SIZE,/* 栈大小 */
                           (void    *)0,/* 用户扩展数据 */
                           (INT16U)(OS_TASK_OPT_STK_CHK |
                                    OS_TASK_OPT_STK_CLR));/* 检查并清空任务栈 */

    os_err = OSTaskCreateExt((void (*)(void *))APP_TASK_TX,/* 任务入口函数 */
                           (void    *)0,/* 任务参数指针 */
                           (OS_STK  *)&App_TXTaskStk[APP_TASK_TX_STK_SIZE - 1],/* 栈顶指针 */
                           (INT8U    )APP_TASK_TX_PRIO,/* 任务优先级 */
                           (INT16U   )APP_TASK_TX_PRIO,/* 任务 ID, 这里与优先级相同 */
                           (OS_STK  *)&App_TXTaskStk[0],/* 栈底指针 */
                           (INT32U   )APP_TASK_TX_STK_SIZE,/* 栈大小 */
                           (void    *)0,/* 用户扩展数据 */
                           (INT16U)(OS_TASK_OPT_STK_CHK |
                                    OS_TASK_OPT_STK_CLR));/* 检查并清空任务栈 */
    
    os_err = OSTaskCreateExt((void (*)(void *))APP_TASK_DBGCTRL,                /* 任务入口函数 */
                           (void   *)0,                                       /* 任务参数指针 */
                           (OS_STK *)&App_DBGCTRLTaskStk[APP_TASK_DBGCTRL_STK_SIZE - 1],/* 栈顶指针 */
                           (INT8U   )APP_TASK_DBGCTRL_PRIO,                     /* 任务优先级 */
                           (INT16U  )APP_TASK_DBGCTRL_PRIO,                     /* 任务 ID, 这里与优先级相同 */
                           (OS_STK *)&App_DBGCTRLTaskStk[0],                    /* 栈底指针 */
                           (INT32U  )APP_TASK_DBGCTRL_STK_SIZE,                 /* 栈大小 */
                           (void   *)0,                                       /* 用户扩展数据 */
                           (INT16U  )(OS_TASK_OPT_STK_CHK |                   /* 检查并清空任务栈 */
                                     OS_TASK_OPT_STK_CLR));
	
}
