/*
 * @Descripttion:
 * @version:
 * @Author: chenbolin@msn.cn
 * @Date: 2021-05-20 10:35:50
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2026-10-06 13:17:29
 */
#ifndef HAL_CONFIG_H
#define HAL_CONFIG_H

#define _PA_Pin(p) (0x00 + p)
#define _PB_Pin(p) (0x10 + p)
#define _PC_Pin(p) (0x20 + p)
#define _PD_Pin(p) (0x30 + p)
#define _PE_Pin(p) (0x40 + p)
#define _PF_Pin(p) (0x50 + p)
#define _PG_Pin(p) (0x60 + p)

#define HAL_ADC_USE_AD7298
#define HAL_CFG_PRESS_SENSOR_TYPE_VOLTAGE

#define HAL_SYS_STATUS_LIGHT _PC_Pin(15) //系统指示灯
#define HAL_AD7298_CS_PIN _PB_Pin(12)
#define HAL_AD7298_RST_PIN _PD_Pin(8)

#define HAL_ADC_CHNL_PRESSURE 2
#define HAL_ADC_CHNL_PRESSURE_VT 0

#define HAL_AUTH_KEY_LEN 16
#define HAL_UUID_LEN 12

#define KB(x) ((x) * 1024)
#define HAL_FLASH_SIZE (KB(1024))

#define HAL_FLASH_BASE_ADDR 0x8000000
#define HAL_FLASH_APP_ADDR (HAL_FLASH_BASE_ADDR + KB(16))
#define HAL_FLASH_OTA_ADDR (HAL_FLASH_BASE_ADDR + KB(256))
#define HAL_FLASH_SETTINGS_ADDR (HAL_FLASH_BASE_ADDR + KB(640))
#define HAL_FLASH_LICENCE_KEY_ADDR (HAL_FLASH_BASE_ADDR + KB(768))
#define HAL_FLASH_OTA_INFO_ADDR (HAL_FLASH_BASE_ADDR + KB(896))
#endif
