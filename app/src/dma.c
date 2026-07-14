#include "dma.h"										    	 
#include "stm32f4xx.h"
#include "ucos_ii.h"	 
#include "uart.h"

INT8U g_send_buff[SEND_BUF_SIZE];	/* 发送数据缓冲区 */
const INT8U TEXT_TO_SEND[]={"ALIENTEK Explorer STM32F4 DMA Test"};

/*
 * DMA 通用配置
 * 下面的寄存器配置方式是固定模板, 如果外设不同需要对应修改
 * 当前为: 存储器到外设 / 8 位数据宽度 / 存储器地址自增
 * DMA_Streamx: DMA 数据流, DMA1_Stream0~7 / DMA2_Stream0~7
 * chx       : DMA 通道选择, DMA_Channel_0~DMA_Channel_7
 * par       : 外设地址
 * mar       : 存储器地址
 * ndtr      : 传输数据量
 */
/*******************************************************************************
 * Name        : MydmaConfig
 * Descript    : DMA 数据流配置函数
 * Input       : no
 * Output      : no
 * Note        : 按存储器到外设模式初始化指定 DMA Stream 的传输参数
 *******************************************************************************/
void MydmaConfig(DMA_Stream_TypeDef *DMA_Streamx,INT32U chx,INT32U par,INT32U mar,INT16U ndtr)
{
    DMA_InitTypeDef  DMA_InitStructure;
    
    if((INT32U)DMA_Streamx>(INT32U)DMA2)/* 判断当前 Stream 属于 DMA2 还是 DMA1 */
    {
      RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA2,ENABLE);/* 使能 DMA2 时钟 */
            
    }else 
    {
      RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA1,ENABLE);/* 使能 DMA1 时钟 */
    }
    DMA_DeInit(DMA_Streamx);
	
    while (DMA_GetCmdStatus(DMA_Streamx) != DISABLE){}/* 等待 DMA 可以配置 */
	
    /* 配置 DMA Stream */
    DMA_InitStructure.DMA_Channel = chx;  /* 通道选择 */
    DMA_InitStructure.DMA_PeripheralBaseAddr = par;/* DMA 外设地址 */
    DMA_InitStructure.DMA_Memory0BaseAddr = mar;/* DMA 存储器 0 地址 */
    DMA_InitStructure.DMA_DIR = DMA_DIR_MemoryToPeripheral;/* 存储器到外设模式 */
    DMA_InitStructure.DMA_BufferSize = ndtr;/* 传输数据量 */
    DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;/* 外设地址不自增 */
    DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable;/* 存储器地址自增 */
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;/* 外设数据宽度: 8 位 */
    DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;/* 存储器数据宽度: 8 位 */
    DMA_InitStructure.DMA_Mode = DMA_Mode_Normal;/* 普通模式 */
    DMA_InitStructure.DMA_Priority = DMA_Priority_Medium;/* 中等优先级 */
    DMA_InitStructure.DMA_FIFOMode = DMA_FIFOMode_Disable;         
    DMA_InitStructure.DMA_FIFOThreshold = DMA_FIFOThreshold_Full;
    DMA_InitStructure.DMA_MemoryBurst = DMA_MemoryBurst_Single;/* 存储器单次突发 */
    DMA_InitStructure.DMA_PeripheralBurst = DMA_PeripheralBurst_Single;/* 外设单次突发 */
    DMA_Init(DMA_Streamx, &DMA_InitStructure);/* 初始化 DMA Stream */
} 

/*******************************************************************************
 * Name        : MydmaEnable
 * Descript    : DMA 传输启动函数
 * Input       : no
 * Output      : no
 * Note        : 重新装载传输计数并使能指定 DMA Stream 开始一次传输
 *******************************************************************************/
void MydmaEnable(DMA_Stream_TypeDef *DMA_Streamx,INT16U ndtr)
{
    DMA_Cmd(DMA_Streamx, DISABLE);                      /* 先关闭 DMA 传输 */
    
    while (DMA_GetCmdStatus(DMA_Streamx) != DISABLE){}	/* 确认 DMA 已经关闭 */
            
    DMA_SetCurrDataCounter(DMA_Streamx,ndtr);          /* 设置本次传输长度 */

    DMA_Cmd(DMA_Streamx, ENABLE);                      /* 重新开启 DMA */
}	  

/*******************************************************************************
 * Name        : MydmaFill
 * Descript    : DMA 发送缓冲填充函数
 * Input       : no
 * Output      : no
 * Note        : 初始化 USART1 TX 对应 DMA，并循环填充测试发送数据
 *******************************************************************************/
void MydmaFill(void)
{
    INT16U i;
    INT8U t = 0;
    INT8U j,mask = 0;
    
    MydmaConfig(DMA2_Stream7,DMA_Channel_4,(u32)&USART1->DR,(u32)g_send_buff,SEND_BUF_SIZE);/* USART1 TX 对应 DMA2 Stream7 Channel4 */
        
    j = sizeof(TEXT_TO_SEND);	   
    for(i = 0;i < SEND_BUF_SIZE;i++)/* 将 ASCII 字符串循环填入发送缓冲区 */
    {
        if(t >= j)/* 字符串结束后补回车换行 */
        {
            if(mask)
            {
                g_send_buff[i] = 0x0a;
                t = 0;
            }
            else 
            {
                g_send_buff[i] = 0x0d;
                mask++;
            }	
        }
        else/* 正常复制 TEXT_TO_SEND 内容 */
        {
            mask = 0;
            g_send_buff[i] = TEXT_TO_SEND[t];
            t++;
        }	   
    }	
}
