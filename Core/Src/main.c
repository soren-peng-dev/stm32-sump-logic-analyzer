/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "dma.h"
#include "i2c.h"
#include "tim.h"
#include "usb_device.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "usbd_cdc_if.h"
/* 上位机下发的两个参数，实际定义在 usbd_cdc_if.c（USB 中断里写，主循环里读）*/
extern volatile uint8_t  sumpRunReq;   /* 1 = 收到 0x01，请求采集一帧 */
extern volatile uint32_t sumpDiv;      /* SUMP 分频值 D，等价于 TIM1 的 ARR */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define SAMPLE_LEN     SUMP_DEPTH   /* 每帧采样点数，值在 usbd_cdc_if.h */
#define SUMP_ARR_MIN   11U          /* ARR 下限：96 MHz / 12 = 8 MHz */
#define SUMP_ARR_MAX   65535U       /* ARR 上限：TIM1 的 ARR 只有 16 位 */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
static uint32_t sampleBuf[SAMPLE_LEN];  /* DMA 目标：每个点一个 32 位 IDR 快照 */
static uint8_t  txBuf[SAMPLE_LEN];      /* 截出低 8 位后的待发数据 */
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_I2C1_Init();
  MX_USB_DEVICE_Init();
  MX_TIM3_Init();
  MX_TIM2_Init();
  MX_TIM1_Init();
  /* USER CODE BEGIN 2 */
	HAL_TIM_PWM_Start (&htim3,TIM_CHANNEL_1 );
	HAL_DMA_Start(htim1.hdma[TIM_DMA_ID_UPDATE ],
		(uint32_t )&GPIOA->IDR,
		(uint32_t )sampleBuf,
		SAMPLE_LEN);
	
	__HAL_TIM_ENABLE_DMA (&htim1 ,TIM_DMA_UPDATE );
	
	HAL_TIM_Base_Start (&htim1);

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
      uint16_t i;
	  uint16_t start;
	  
    /* 心跳灯：主循环还活着 */
    HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
    HAL_Delay(100);

    /* ---- 1. 采样率变更：SUMP 下发的分频值 D 直接写进 TIM1 的 ARR ---- */
    if (sumpDiv < SUMP_ARR_MIN) { sumpDiv = SUMP_ARR_MIN; }
    if (sumpDiv > SUMP_ARR_MAX) { sumpDiv = SUMP_ARR_MAX; }
    if (sumpDiv != __HAL_TIM_GetAutoreload(&htim1))
    {
        HAL_TIM_Base_Stop(&htim1);
        __HAL_TIM_SET_COUNTER(&htim1, 0);
        __HAL_TIM_SET_AUTORELOAD(&htim1, sumpDiv);
        HAL_TIM_Base_Start(&htim1);
    }

    /* ---- 2. 上位机发了 0x01：停表 -> 快照 -> 续表 -> 分 16 包发出 ---- */
    if (sumpRunReq)
    {
		uint16_t  trig   = 0;
		uint8_t   found  = 0;
		uint16_t  j;
        sumpRunReq = 0;
        HAL_TIM_Base_Stop(&htim1);       		/* 先停表，防止拷贝途中被 DMA 覆盖 */
        /* ① 先记下写指针：万一找不到跳变，就用它当起点（等于第 3 步的行为） */
        start = (uint16_t)(SAMPLE_LEN -
                __HAL_DMA_GET_COUNTER(htim1.hdma[TIM_DMA_ID_UPDATE]));

        /* ② 在这 16384 个点里找 CH1 的上升沿：前一个点是低，后一个点是高 */
        for (j = 1; j < SAMPLE_LEN; j++)
        {
            if ((((uint8_t)sampleBuf[j - 1]) & 0x02) == 0x00 &&
                (((uint8_t)sampleBuf[j])     & 0x02) == 0x02)
            {
                trig  = j;                     /* 记下它在几号格子 */
                found = 1;
                break;                          /* 找到第一个就停，不用扫完 */
            }
        }

        /* ③ 找到就把起点挪到"跳变往回数 8192 个" */
        if (found)
        {
            uint16_t pre = SAMPLE_LEN / 2;      /* 一半 = 8192 */
            if (trig >= pre) { start = trig - pre; }
            else             { start = (uint16_t)(SAMPLE_LEN + trig - pre); }
        }
		
		
		
		for (i = 0; i < SAMPLE_LEN; i++)
        {
			uint16_t k = start + i;
			if (k >= SAMPLE_LEN) { k -= SAMPLE_LEN; }  
			txBuf[i] = (uint8_t)sampleBuf[k]; 
		}
        HAL_TIM_Base_Start(&htim1);
        for (i = 0; i < SAMPLE_LEN; i += 64)
        {
            while (CDC_Transmit_FS(&txBuf[i], 64) != USBD_OK) { }  /* 64 B = 一个全速包 */
        }
    }

  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 25;
  RCC_OscInitStruct.PLL.PLLN = 192;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM11 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM11)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
