/*
 * @Author: chenbolin@msn.cn
 * @Date: 2023-02-27 14:45:39
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2023-06-03 16:01:33
 * @FilePath: \ControlBox_V2\Usr\Hal\HalFlash.c
 * @Description: 
 * 
 * Copyright (c) 2023 by ${git_name_email}, All Rights Reserved. 
 */
#include "HalFlash.h"

#define ADDR_FLASH_SECTOR_0 ((uint32_t)0x08000000)  /* Base @ of Sector 0, 16 Kbyte */
#define ADDR_FLASH_SECTOR_1 ((uint32_t)0x08004000)  /* Base @ of Sector 1, 16 Kbyte */
#define ADDR_FLASH_SECTOR_2 ((uint32_t)0x08008000)  /* Base @ of Sector 2, 16 Kbyte */
#define ADDR_FLASH_SECTOR_3 ((uint32_t)0x0800C000)  /* Base @ of Sector 3, 16 Kbyte */
#define ADDR_FLASH_SECTOR_4 ((uint32_t)0x08010000)  /* Base @ of Sector 4, 64 Kbyte */
#define ADDR_FLASH_SECTOR_5 ((uint32_t)0x08020000)  /* Base @ of Sector 5, 128 Kbyte */
#define ADDR_FLASH_SECTOR_6 ((uint32_t)0x08040000)  /* Base @ of Sector 6, 128 Kbyte */
#define ADDR_FLASH_SECTOR_7 ((uint32_t)0x08060000)  /* Base @ of Sector 7, 128 Kbyte */
#define ADDR_FLASH_SECTOR_8 ((uint32_t)0x08080000)  /* Base @ of Sector 8, 128 Kbyte */
#define ADDR_FLASH_SECTOR_9 ((uint32_t)0x080A0000)  /* Base @ of Sector 9, 128 Kbyte */
#define ADDR_FLASH_SECTOR_10 ((uint32_t)0x080C0000) /* Base @ of Sector 10, 128 Kbyte */
#define ADDR_FLASH_SECTOR_11 ((uint32_t)0x080E0000) /* Base @ of Sector 11, 128 Kbyte */

static uint32_t getSector(uint32_t Address)
{
    uint32_t sector = 0;

    if ((Address < ADDR_FLASH_SECTOR_1) && (Address >= ADDR_FLASH_SECTOR_0))
    {
        sector = FLASH_SECTOR_0;
    }
    else if ((Address < ADDR_FLASH_SECTOR_2) && (Address >= ADDR_FLASH_SECTOR_1))
    {
        sector = FLASH_SECTOR_1;
    }
    else if ((Address < ADDR_FLASH_SECTOR_3) && (Address >= ADDR_FLASH_SECTOR_2))
    {
        sector = FLASH_SECTOR_2;
    }
    else if ((Address < ADDR_FLASH_SECTOR_4) && (Address >= ADDR_FLASH_SECTOR_3))
    {
        sector = FLASH_SECTOR_3;
    }
    else if ((Address < ADDR_FLASH_SECTOR_5) && (Address >= ADDR_FLASH_SECTOR_4))
    {
        sector = FLASH_SECTOR_4;
    }
    else if ((Address < ADDR_FLASH_SECTOR_6) && (Address >= ADDR_FLASH_SECTOR_5))
    {
        sector = FLASH_SECTOR_5;
    }
    else if ((Address < ADDR_FLASH_SECTOR_7) && (Address >= ADDR_FLASH_SECTOR_6))
    {
        sector = FLASH_SECTOR_6;
    }
    else if ((Address < ADDR_FLASH_SECTOR_8) && (Address >= ADDR_FLASH_SECTOR_7))
    {
        sector = FLASH_SECTOR_7;
    }
    else if ((Address < ADDR_FLASH_SECTOR_9) && (Address >= ADDR_FLASH_SECTOR_8))
    {
        sector = FLASH_SECTOR_8;
    }
    else if ((Address < ADDR_FLASH_SECTOR_10) && (Address >= ADDR_FLASH_SECTOR_9))
    {
        sector = FLASH_SECTOR_9;
    }
    else if ((Address < ADDR_FLASH_SECTOR_11) && (Address >= ADDR_FLASH_SECTOR_10))
    {
        sector = FLASH_SECTOR_10;
    }
    else
    {
        sector = FLASH_SECTOR_11;
    }

    return sector;
}

void HalFlashErase(uint32_t addr, uint32_t len)
{
    uint32_t startSector;
    uint32_t sectorError;
    FLASH_EraseInitTypeDef pEraseInit;
    HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                           FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);

    startSector = getSector(addr);

    pEraseInit.TypeErase = TYPEERASE_SECTORS;
    pEraseInit.Sector = startSector;
    pEraseInit.NbSectors = 1;
    pEraseInit.VoltageRange = VOLTAGE_RANGE_3;

    HAL_FLASHEx_Erase(&pEraseInit, &sectorError);
    HAL_FLASH_Lock();
}

void HalFlashByteWrite(uint32_t addr, uint8_t *data, uint32_t len)
{
    int i;

    HAL_FLASH_Unlock();
    
    for(i = 0; i < len; i++)
    {
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_BYTE, addr + i, data[i]);
    }
    HAL_FLASH_Lock();
}

void HalFlashWrite(uint32_t addr, uint8_t *data, uint32_t len)
{
    int i, num;
    int lastByte;
    uint32_t wdata;
    uint32_t offset = addr;

    HAL_FLASH_Unlock();
    num = len  / sizeof(uint32_t);

    for(i = 0; i < num; i++)
    {
        memcpy(&wdata, data + i * sizeof(uint32_t), sizeof(uint32_t));
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, offset + i * sizeof(uint32_t), wdata);
    }

    lastByte = len % sizeof(uint32_t);
    if(lastByte)
    {
        wdata = 0xffffffff;
        memcpy(&wdata, data + num * sizeof(uint32_t), lastByte);
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, offset + num * sizeof(uint32_t), wdata);
    }
    HAL_FLASH_Lock();
}


void HalFlashRead(uint32_t addr, uint8_t *buf, uint32_t bufSize)
{
    uint8_t *flashAddr = (uint8_t *)addr;
    memcpy(buf, flashAddr, bufSize);
}
