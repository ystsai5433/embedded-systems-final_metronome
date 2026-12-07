/* USER CODE BEGIN Header */

/**

  * @file           : main.c

  * @brief          : Main program body - BPM-controlled metronome test

  * @attention

  *

  * Copyright (c) 2026 STMicroelectronics.

  * All rights reserved.

  *

  * This software is licensed under terms that can be found in the LICENSE file

  * in the root directory of this software component.

  * If no LICENSE file comes with this software, it is provided AS-IS.

  *

  */

/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/

#include "main.h"

/* Private includes ----------------------------------------------------------*/

/* USER CODE BEGIN Includes */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/

/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/

/* USER CODE BEGIN PD */
#define METRONOME_BPM       60U
#define METRONOME_MIN_BPM   40U
#define METRONOME_MAX_BPM   240U
#define BUZZER_PULSE_MS     80U
#define UART_RX_BUFFER_SIZE 32U

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/

/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

TIM_HandleTypeDef htim6;

UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
static volatile uint32_t buzzer_off_tick = 0U;
static volatile uint8_t buzzer_active = 0U;
static volatile uint8_t metronome_running = 0U;

static uint32_t metronome_bpm = METRONOME_BPM;

static uint8_t uart_rx_byte = 0U;
static char uart_rx_buffer[UART_RX_BUFFER_SIZE];
static volatile uint8_t uart_command_ready = 0U; /* 0: none, 1: command, 2: overflow */
static uint8_t uart_rx_index = 0U;
static uint8_t uart_discard_line = 0U;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/

void SystemClock_Config(void);

static void MX_GPIO_Init(void);

static void MX_TIM6_Init(void);

static void MX_USART1_UART_Init(void);

/* USER CODE BEGIN PFP */
static uint32_t Metronome_GetCounterClockHz(void);
static uint8_t Metronome_SetBPM(uint32_t bpm);
static void Metronome_Start(void);
static void Metronome_Stop(void);
static void UART_SendString(const char *text);
static void UART_ProcessCommand(char *command);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static uint32_t Metronome_GetCounterClockHz(void)
{
    RCC_ClkInitTypeDef clock_config = {0};
    uint32_t flash_latency = 0U;
    uint32_t tim6_clock_hz = HAL_RCC_GetPCLK1Freq();

    HAL_RCC_GetClockConfig(&clock_config, &flash_latency);

    /* APB timer clock is PCLK1, or 2 * PCLK1 when APB1 prescaler > 1. */
    if (clock_config.APB1CLKDivider != RCC_HCLK_DIV1)
    {
        tim6_clock_hz *= 2U;
    }

    /* Account for the TIM6 prescaler. */
    tim6_clock_hz /= (htim6.Init.Prescaler + 1U);

    return tim6_clock_hz;
}

static uint8_t Metronome_SetBPM(uint32_t bpm)
{
    uint32_t counter_clock_hz;
    uint64_t period_ticks;
    uint8_t was_running = metronome_running;

    if ((bpm < METRONOME_MIN_BPM) || (bpm > METRONOME_MAX_BPM))
    {
        return 0U;
    }

    counter_clock_hz = Metronome_GetCounterClockHz();
    if (counter_clock_hz == 0U)
    {
        return 0U;
    }

    /* One beat interval is 60 / BPM seconds. */
    period_ticks = (((uint64_t)counter_clock_hz * 60ULL) + (bpm / 2U)) / bpm;

    /* TIM6 is a 16-bit timer: ARR is 0..65535. */
    if ((period_ticks == 0ULL) || (period_ticks > 65536ULL))
    {
        return 0U;
    }

    /* Restart the current interval so the new BPM takes effect immediately. */
    if (was_running != 0U)
    {
        metronome_running = 0U;
        if (HAL_TIM_Base_Stop_IT(&htim6) != HAL_OK)
        {
            metronome_running = 1U;
            return 0U;
        }
    }

    htim6.Init.Period = (uint32_t)(period_ticks - 1ULL);
    __HAL_TIM_SET_AUTORELOAD(&htim6, htim6.Init.Period);
    __HAL_TIM_SET_COUNTER(&htim6, 0U);
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    HAL_NVIC_ClearPendingIRQ(TIM6_DAC_IRQn);

    metronome_bpm = bpm;

    if (was_running != 0U)
    {
        metronome_running = 1U;
        if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK)
        {
            metronome_running = 0U;
            return 0U;
        }
    }

    return 1U;
}

static void Metronome_Start(void)
{
    if (metronome_running != 0U)
    {
        return;
    }

    /* Make sure the buzzer is silent before starting. */
    HAL_GPIO_WritePin(ARD_D7_GPIO_Port, ARD_D7_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(LED_BEAT_GPIO_Port, LED_BEAT_Pin, GPIO_PIN_RESET);
    buzzer_active = 0U;

    __HAL_TIM_SET_COUNTER(&htim6, 0U);
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    HAL_NVIC_ClearPendingIRQ(TIM6_DAC_IRQn);

    metronome_running = 1U;

    if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK)
    {
        metronome_running = 0U;
        Error_Handler();
    }
}

static void Metronome_Stop(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    (void)HAL_TIM_Base_Stop_IT(&htim6);
    metronome_running = 0U;
    buzzer_active = 0U;

    HAL_GPIO_WritePin(ARD_D7_GPIO_Port, ARD_D7_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(LED_BEAT_GPIO_Port, LED_BEAT_Pin, GPIO_PIN_RESET);

    __HAL_TIM_SET_COUNTER(&htim6, 0U);
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    HAL_NVIC_ClearPendingIRQ(TIM6_DAC_IRQn);

    __set_PRIMASK(primask);
}

static void UART_SendString(const char *text)
{
    (void)HAL_UART_Transmit(&huart1,
                            (uint8_t *)text,
                            (uint16_t)strlen(text),
                            1000U);
}

static void UART_ProcessCommand(char *command)
{
    char response[64];
    char *value;
    char *end_ptr;
    unsigned long requested_bpm;
    size_t length;

    /* Convert the command to uppercase. */
    for (char *p = command; *p != '\0'; ++p)
    {
        *p = (char)toupper((unsigned char)*p);
    }

    /* Remove leading and trailing spaces/tabs. */
    while ((*command == ' ') || (*command == '\t'))
    {
        ++command;
    }

    length = strlen(command);
    while ((length > 0U) &&
           ((command[length - 1U] == ' ') || (command[length - 1U] == '\t')))
    {
        command[--length] = '\0';
    }

    if (strcmp(command, "START") == 0)
    {
        Metronome_Start();
        UART_SendString("OK STARTED\r\n");
    }
    else if ((strcmp(command, "STOP") == 0) ||
             (strcmp(command, "PAUSE") == 0))
    {
        Metronome_Stop();
        UART_SendString("OK STOPPED\r\n");
    }
    else if (strcmp(command, "STATUS") == 0)
    {
        (void)snprintf(response, sizeof(response),
                       "%s BPM=%lu\r\n",
                       (metronome_running != 0U) ? "RUNNING" : "STOPPED",
                       (unsigned long)metronome_bpm);
        UART_SendString(response);
    }
    else if ((strncmp(command, "BPM", 3U) == 0) &&
             ((command[3] == ' ') || (command[3] == '\t') || (command[3] == '=')))
    {
        value = command + 3;
        while ((*value == ' ') || (*value == '\t') || (*value == '='))
        {
            ++value;
        }

        requested_bpm = strtoul(value, &end_ptr, 10);

        if ((end_ptr == value) || (*end_ptr != '\0') ||
            (requested_bpm < METRONOME_MIN_BPM) ||
            (requested_bpm > METRONOME_MAX_BPM))
        {
            UART_SendString("ERR BPM range is 40-240. Use: BPM 120\r\n");
        }
        else if (Metronome_SetBPM((uint32_t)requested_bpm) != 0U)
        {
            (void)snprintf(response, sizeof(response),
                           "OK BPM=%lu\r\n", requested_bpm);
            UART_SendString(response);
        }
        else
        {
            UART_SendString("ERR BPM update failed\r\n");
        }
    }
    else if (strcmp(command, "HELP") == 0)
    {
        UART_SendString("Commands: BPM 40-240, START, STOP/PAUSE, STATUS, HELP\r\n");
    }
    else if (command[0] != '\0')
    {
        UART_SendString("ERR Unknown command. Type HELP\r\n");
    }
}

/* USER CODE END 0 */

/**

  * @brief  The application entry point.

  * @retval int

  */

int main(void)
{
    /* USER CODE BEGIN 1 */
    /* USER CODE END 1 */

    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();
    MX_TIM6_Init();
    MX_USART1_UART_Init();

    /* USER CODE BEGIN 2 */

    /* Set the default tempo, but wait for START from the PC. */
    if (Metronome_SetBPM(METRONOME_BPM) == 0U)
    {
        Error_Handler();
    }

    HAL_GPIO_WritePin(ARD_D7_GPIO_Port, ARD_D7_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(LED_BEAT_GPIO_Port, LED_BEAT_Pin, GPIO_PIN_RESET);

    /* Start interrupt-driven UART reception, one byte at a time. */
    if (HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1U) != HAL_OK)
    {
        Error_Handler();
    }

    UART_SendString("METRONOME READY\r\n");
    UART_SendString("Commands: BPM 40-240, START, STOP/PAUSE, STATUS, HELP\r\n");

    /* USER CODE END 2 */

    /* Infinite loop */
    /* USER CODE BEGIN WHILE */
    while (1)
    {
        /* USER CODE END WHILE */

        /* USER CODE BEGIN 3 */

        /* Process a complete command outside the UART interrupt. */
        if (uart_command_ready != 0U)
        {
            char command_copy[UART_RX_BUFFER_SIZE];
            uint8_t command_state;
            uint32_t primask = __get_PRIMASK();

            __disable_irq();

            command_state = uart_command_ready;
            if (command_state == 1U)
            {
                memcpy(command_copy, uart_rx_buffer, sizeof(command_copy));
                command_copy[UART_RX_BUFFER_SIZE - 1U] = '\0';
            }

            uart_command_ready = 0U;
            __set_PRIMASK(primask);

            if (command_state == 1U)
            {
                UART_ProcessCommand(command_copy);
            }
            else if (command_state == 2U)
            {
                UART_SendString("ERR command too long\r\n");
            }
        }

        /* Turn the active-low buzzer off after the requested pulse width. */
        {
            uint32_t primask = __get_PRIMASK();
            __disable_irq();

            if ((buzzer_active != 0U) &&
                ((int32_t)(HAL_GetTick() - buzzer_off_tick) >= 0))
            {
                HAL_GPIO_WritePin(ARD_D7_GPIO_Port,
                                  ARD_D7_Pin,
                                  GPIO_PIN_SET);
                buzzer_active = 0U;
            }

            __set_PRIMASK(primask);
        }

        __WFI();

        /* USER CODE END 3 */
    }
}

void SystemClock_Config(void)

{

  RCC_OscInitTypeDef RCC_OscInitStruct = {0};

  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /* Configure the main internal regulator output voltage

  */

  if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK)

  {

    Error_Handler();

  }

  /* Initializes the RCC Oscillators according to the specified parameters

  * in the RCC_OscInitTypeDef structure.

  */

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_MSI;

  RCC_OscInitStruct.MSIState = RCC_MSI_ON;

  RCC_OscInitStruct.MSICalibrationValue = 0;

  RCC_OscInitStruct.MSIClockRange = RCC_MSIRANGE_6;

  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;

  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_MSI;

  RCC_OscInitStruct.PLL.PLLM = 1;

  RCC_OscInitStruct.PLL.PLLN = 40;

  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV7;

  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;

  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;

  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)

  {

    Error_Handler();

  }

  /* Initializes the CPU, AHB and APB buses clocks

  */

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK

                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;

  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;

  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;

  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;

  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)

  {

    Error_Handler();

  }

}

/**

  * @brief TIM6 Initialization Function

  * @param None

  * @retval None

  */

static void MX_TIM6_Init(void)

{

  /* USER CODE BEGIN TIM6_Init 0 */

  /* USER CODE END TIM6_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM6_Init 1 */

  /* USER CODE END TIM6_Init 1 */

  htim6.Instance = TIM6;

  htim6.Init.Prescaler = 7999;

  htim6.Init.CounterMode = TIM_COUNTERMODE_UP;

  htim6.Init.Period = 4999;

  htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

  if (HAL_TIM_Base_Init(&htim6) != HAL_OK)

  {

    Error_Handler();

  }

  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;

  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;

  if (HAL_TIMEx_MasterConfigSynchronization(&htim6, &sMasterConfig) != HAL_OK)

  {

    Error_Handler();

  }

  /* USER CODE BEGIN TIM6_Init 2 */

  /* USER CODE END TIM6_Init 2 */

}

/**

  * @brief USART1 Initialization Function

  * @param None

  * @retval None

  */

static void MX_USART1_UART_Init(void)

{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */

  huart1.Instance = USART1;

  huart1.Init.BaudRate = 115200;

  huart1.Init.WordLength = UART_WORDLENGTH_8B;

  huart1.Init.StopBits = UART_STOPBITS_1;

  huart1.Init.Parity = UART_PARITY_NONE;

  huart1.Init.Mode = UART_MODE_TX_RX;

  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;

  huart1.Init.OverSampling = UART_OVERSAMPLING_16;

  huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;

  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

  if (HAL_UART_Init(&huart1) != HAL_OK)

  {

    Error_Handler();

  }

  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**

  * @brief GPIO Initialization Function

  * @param None

  * @retval None

  */

static void MX_GPIO_Init(void)

{

  GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */

  __HAL_RCC_GPIOE_CLK_ENABLE();

  __HAL_RCC_GPIOC_CLK_ENABLE();

  __HAL_RCC_GPIOA_CLK_ENABLE();

  __HAL_RCC_GPIOB_CLK_ENABLE();

  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(GPIOE, M24SR64_Y_RF_DISABLE_Pin|M24SR64_Y_GPO_Pin|ISM43362_RST_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(GPIOA, ARD_D10_Pin|SPBTLE_RF_RST_Pin|ARD_D9_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(ARD_D7_GPIO_Port, ARD_D7_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(GPIOB, ARD_D8_Pin|ISM43362_BOOT0_Pin|ISM43362_WAKEUP_Pin|LED_BEAT_Pin

                          |SPSGRF_915_SDN_Pin|ARD_D5_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(GPIOD, USB_OTG_FS_PWR_EN_Pin|PMOD_RESET_Pin|STSAFE_A100_RESET_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(SPBTLE_RF_SPI3_CSN_GPIO_Port, SPBTLE_RF_SPI3_CSN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(GPIOC, VL53L0X_XSHUT_Pin|LED3_WIFI__LED4_BLE_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(SPSGRF_915_SPI3_CSN_GPIO_Port, SPSGRF_915_SPI3_CSN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */

  HAL_GPIO_WritePin(ISM43362_SPI3_CSN_GPIO_Port, ISM43362_SPI3_CSN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pins : M24SR64_Y_RF_DISABLE_Pin M24SR64_Y_GPO_Pin ISM43362_RST_Pin ISM43362_SPI3_CSN_Pin */

  GPIO_InitStruct.Pin = M24SR64_Y_RF_DISABLE_Pin|M24SR64_Y_GPO_Pin|ISM43362_RST_Pin|ISM43362_SPI3_CSN_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : USB_OTG_FS_OVRCR_EXTI3_Pin SPSGRF_915_GPIO3_EXTI5_Pin SPBTLE_RF_IRQ_EXTI6_Pin ISM43362_DRDY_EXTI1_Pin */

  GPIO_InitStruct.Pin = USB_OTG_FS_OVRCR_EXTI3_Pin|SPSGRF_915_GPIO3_EXTI5_Pin|SPBTLE_RF_IRQ_EXTI6_Pin|ISM43362_DRDY_EXTI1_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pin : BUTTON_EXTI13_Pin */

  GPIO_InitStruct.Pin = BUTTON_EXTI13_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(BUTTON_EXTI13_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_A5_Pin ARD_A4_Pin ARD_A3_Pin ARD_A2_Pin

                           ARD_A1_Pin ARD_A0_Pin */

  GPIO_InitStruct.Pin = ARD_A5_Pin|ARD_A4_Pin|ARD_A3_Pin|ARD_A2_Pin

                          |ARD_A1_Pin|ARD_A0_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG_ADC_CONTROL;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_D1_Pin ARD_D0_Pin */

  GPIO_InitStruct.Pin = ARD_D1_Pin|ARD_D0_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF8_UART4;

  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_D10_Pin ARD_D7_Pin SPBTLE_RF_RST_Pin ARD_D9_Pin */

  GPIO_InitStruct.Pin = ARD_D10_Pin|ARD_D7_Pin|SPBTLE_RF_RST_Pin|ARD_D9_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : ARD_D4_Pin */

  GPIO_InitStruct.Pin = ARD_D4_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  GPIO_InitStruct.Alternate = GPIO_AF1_TIM2;

  HAL_GPIO_Init(ARD_D4_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_D13_Pin ARD_D12_Pin ARD_D11_Pin */

  GPIO_InitStruct.Pin = ARD_D13_Pin|ARD_D12_Pin|ARD_D11_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF5_SPI1;

  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : ARD_D3_Pin */

  GPIO_InitStruct.Pin = ARD_D3_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(ARD_D3_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : ARD_D6_Pin */

  GPIO_InitStruct.Pin = ARD_D6_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG_ADC_CONTROL;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(ARD_D6_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_D8_Pin ISM43362_BOOT0_Pin ISM43362_WAKEUP_Pin LED_BEAT_Pin

                           SPSGRF_915_SDN_Pin ARD_D5_Pin SPSGRF_915_SPI3_CSN_Pin */

  GPIO_InitStruct.Pin = ARD_D8_Pin|ISM43362_BOOT0_Pin|ISM43362_WAKEUP_Pin|LED_BEAT_Pin

                          |SPSGRF_915_SDN_Pin|ARD_D5_Pin|SPSGRF_915_SPI3_CSN_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : DFSDM1_DATIN2_Pin DFSDM1_CKOUT_Pin */

  GPIO_InitStruct.Pin = DFSDM1_DATIN2_Pin|DFSDM1_CKOUT_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  GPIO_InitStruct.Alternate = GPIO_AF6_DFSDM1;

  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : QUADSPI_CLK_Pin QUADSPI_NCS_Pin OQUADSPI_BK1_IO0_Pin QUADSPI_BK1_IO1_Pin

                           QUAD_SPI_BK1_IO2_Pin QUAD_SPI_BK1_IO3_Pin */

  GPIO_InitStruct.Pin = QUADSPI_CLK_Pin|QUADSPI_NCS_Pin|OQUADSPI_BK1_IO0_Pin|QUADSPI_BK1_IO1_Pin

                          |QUAD_SPI_BK1_IO2_Pin|QUAD_SPI_BK1_IO3_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF10_QUADSPI;

  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : INTERNAL_I2C2_SCL_Pin INTERNAL_I2C2_SDA_Pin */

  GPIO_InitStruct.Pin = INTERNAL_I2C2_SCL_Pin|INTERNAL_I2C2_SDA_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF4_I2C2;

  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : INTERNAL_UART3_TX_Pin INTERNAL_UART3_RX_Pin */

  GPIO_InitStruct.Pin = INTERNAL_UART3_TX_Pin|INTERNAL_UART3_RX_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF7_USART3;

  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : LPS22HB_INT_DRDY_EXTI0_Pin LSM6DSL_INT1_EXTI11_Pin ARD_D2_Pin HTS221_DRDY_EXTI15_Pin

                           PMOD_IRQ_EXTI12_Pin */

  GPIO_InitStruct.Pin = LPS22HB_INT_DRDY_EXTI0_Pin|LSM6DSL_INT1_EXTI11_Pin|ARD_D2_Pin|HTS221_DRDY_EXTI15_Pin

                          |PMOD_IRQ_EXTI12_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : USB_OTG_FS_PWR_EN_Pin SPBTLE_RF_SPI3_CSN_Pin PMOD_RESET_Pin STSAFE_A100_RESET_Pin */

  GPIO_InitStruct.Pin = USB_OTG_FS_PWR_EN_Pin|SPBTLE_RF_SPI3_CSN_Pin|PMOD_RESET_Pin|STSAFE_A100_RESET_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : VL53L0X_XSHUT_Pin LED3_WIFI__LED4_BLE_Pin */

  GPIO_InitStruct.Pin = VL53L0X_XSHUT_Pin|LED3_WIFI__LED4_BLE_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : VL53L0X_GPIO1_EXTI7_Pin LSM3MDL_DRDY_EXTI8_Pin */

  GPIO_InitStruct.Pin = VL53L0X_GPIO1_EXTI7_Pin|LSM3MDL_DRDY_EXTI8_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : USB_OTG_FS_VBUS_Pin */

  GPIO_InitStruct.Pin = USB_OTG_FS_VBUS_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  HAL_GPIO_Init(USB_OTG_FS_VBUS_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : USB_OTG_FS_ID_Pin USB_OTG_FS_DM_Pin USB_OTG_FS_DP_Pin */

  GPIO_InitStruct.Pin = USB_OTG_FS_ID_Pin|USB_OTG_FS_DM_Pin|USB_OTG_FS_DP_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF10_OTG_FS;

  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : INTERNAL_SPI3_SCK_Pin INTERNAL_SPI3_MISO_Pin INTERNAL_SPI3_MOSI_Pin */

  GPIO_InitStruct.Pin = INTERNAL_SPI3_SCK_Pin|INTERNAL_SPI3_MISO_Pin|INTERNAL_SPI3_MOSI_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF6_SPI3;

  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : PMOD_SPI2_SCK_Pin */

  GPIO_InitStruct.Pin = PMOD_SPI2_SCK_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF5_SPI2;

  HAL_GPIO_Init(PMOD_SPI2_SCK_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : PMOD_UART2_CTS_Pin PMOD_UART2_RTS_Pin PMOD_UART2_TX_Pin PMOD_UART2_RX_Pin */

  GPIO_InitStruct.Pin = PMOD_UART2_CTS_Pin|PMOD_UART2_RTS_Pin|PMOD_UART2_TX_Pin|PMOD_UART2_RX_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF7_USART2;

  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_D15_Pin ARD_D14_Pin */

  GPIO_InitStruct.Pin = ARD_D15_Pin|ARD_D14_Pin;

  GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;

  GPIO_InitStruct.Pull = GPIO_NOPULL;

  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

  GPIO_InitStruct.Alternate = GPIO_AF4_I2C1;

  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* EXTI interrupt init*/

  HAL_NVIC_SetPriority(EXTI9_5_IRQn, 0, 0);

  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);

  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */

}

/* USER CODE BEGIN 4 */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        char received_char = (char)uart_rx_byte;

        if (uart_discard_line != 0U)
        {
            /* Keep discarding until the end of the overlong line. */
            if ((received_char == '\r') || (received_char == '\n'))
            {
                uart_discard_line = 0U;
                uart_rx_index = 0U;
            }
        }
        else if (uart_command_ready == 0U)
        {
            if ((received_char == '\r') || (received_char == '\n'))
            {
                if (uart_rx_index > 0U)
                {
                    uart_rx_buffer[uart_rx_index] = '\0';
                    uart_command_ready = 1U;
                }
                uart_rx_index = 0U;
            }
            else if (uart_rx_index < (UART_RX_BUFFER_SIZE - 1U))
            {
                uart_rx_buffer[uart_rx_index++] = received_char;
            }
            else
            {
                /* Discard the rest of an overlong command until line ending. */
                uart_rx_index = 0U;
                uart_discard_line = 1U;
                uart_command_ready = 2U;
            }
        }

        /* Re-arm reception for the next byte. */
        if (HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1U) != HAL_OK)
        {
            /* The main loop can still report the last completed command. */
        }
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if ((htim->Instance == TIM6) && (metronome_running != 0U))
    {
        HAL_GPIO_TogglePin(LED_BEAT_GPIO_Port, LED_BEAT_Pin);

        /* The buzzer module is active-low: RESET turns it on. */
        HAL_GPIO_WritePin(ARD_D7_GPIO_Port, ARD_D7_Pin, GPIO_PIN_RESET);

        buzzer_off_tick = HAL_GetTick() + BUZZER_PULSE_MS;
        buzzer_active = 1U;
    }
}

/* USER CODE END 4 */

/**

  * @brief  This function is executed in case of error occurrence.

  * @retval None

  */

void Error_Handler(void)

{

  /* USER CODE BEGIN Error_Handler_Debug */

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

    (void)file;

    (void)line;

  /* USER CODE END 6 */

}

#endif /* USE_FULL_ASSERT */
