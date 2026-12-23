/*
 * @Author: chenbolin@msn.cn
 * @Date: 2023-02-27 14:45:39
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2023-03-17 17:21:35
 * @FilePath: \Usr\Hal\HalCtype.h
 * @Description: 
 * 
 * Copyright (c) 2023 by ${git_name_email}, All Rights Reserved. 
 */
#ifndef HAL_CTYPE_H
#define HAL_CTYPE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stm32f4xx.h"

#undef bool
#define bool unsigned char
#undef uint8_t 
#define uint8_t unsigned char
#undef uint16_t 
#define uint16_t unsigned short
#undef uint32_t
#define uint32_t unsigned int
#undef int8_t 
#define int8_t signed char
#undef int16_t 
#define int16_t signed short
#undef int32_t
#define int32_t signed int
#undef uint64_t
#define uint64_t unsigned long long int
#undef int64_t
#define int64_t long long int

#undef true
#define true (1)
#undef false
#define false (0)

#ifndef NULL
#define NULL ((void *)0)
#endif

#include "HalConfig.h"
#endif

