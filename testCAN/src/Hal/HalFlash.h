#ifndef HAL_FLASH_H
#define HAL_FLASH_H

#include "HalCtype.h"

void HalFlashByteWrite(uint32_t addr, uint8_t *data, uint32_t len);
void HalFlashErase(uint32_t addr, uint32_t len);
void HalFlashWrite(uint32_t addr, uint8_t *data, uint32_t len);
void HalFlashRead(uint32_t addr, uint8_t *buf, uint32_t bufSize);

#endif // HAL_FLASH_H

