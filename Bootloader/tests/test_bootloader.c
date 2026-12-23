/**
 * @file    test_bootloader.c
 * @brief   F407VGT6 Bootloader 工程 PC 端集成自检
 * @note    用 VirtualAlloc 把 0x08000000 起的 1 MB 映射到进程地址空间，
 *          从而让 bl_flash_read/write 与 bl_sys_get_node_id() 的绝对地址访问
 *          在 PC 上真实可执行；HAL 由 tests/hal_stub 提供。
 *          构建：见 tests/build_test.bat（gcc -std=c99 -Wall -Wextra -Werror）。
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

#include "stm32f4xx_hal.h"
#include "bl_port.h"
#include "bl_config.h"
#include "bl_flash_map.h"
#include "bl_crc32.h"
#include "bl_can.h"
#include "bl_image.h"
#include "bl_core.h"
#include "bl_board.h"
#include "bl_indicator.h"

static int s_pass, s_fail;

#define CHECK(cond, msg) do {                                                   \
    if (cond) { s_pass++; }                                                     \
    else { s_fail++; printf("  [FAIL] %s (line %d)\n", (msg), __LINE__); }      \
} while (0)

/* 桩导出的观测状态 */
extern uint32_t stub_can_init_cnt, stub_can_last_prescaler;
extern uint32_t stub_can_last_bs1, stub_can_last_bs2, stub_can_last_sjw;
extern uint32_t stub_filter_cnt;
extern CAN_FilterTypeDef stub_filters[32];
extern uint32_t stub_erase_cnt, stub_erase_first, stub_erase_last, stub_erase_nb;
extern uint32_t stub_prog_cnt;
extern uint32_t stub_tx_cnt, stub_tx_id, stub_tx_dlc;
extern uint8_t  stub_tx_data[8];
extern uint32_t stub_gpio_init_cnt;
extern uint32_t stub_gpio_write_cnt, stub_gpio_last_pin, stub_gpio_last_state;
extern uint32_t stub_nvic_enabled[2];
void stub_can_inject(CAN_HandleTypeDef *h, uint32_t id, uint8_t dlc, const uint8_t *data);
void stub_tick(uint32_t n);
void stub_reset(void);

/* 不链接 sdk/Src/main.o（避免 main 重定义），由测试提供 CAN 句柄与 Error_Handler */
CAN_HandleTypeDef hcan1;
CAN_HandleTypeDef hcan2;
void Error_Handler(void) { }

static int map_flash(void)
{
    void *p = VirtualAlloc((LPVOID)(uintptr_t)BL_CHIP_FLASH_BASE,
                           (SIZE_T)BL_CHIP_FLASH_SIZE,
                           MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (p == NULL) {
        printf("  [WARN] 无法映射 0x08000000，跳过 Flash/Node_ID 相关断言\n");
        return 0;
    }
    memset(p, 0xFF, (size_t)BL_CHIP_FLASH_SIZE);
    return 1;
}

static void test_config(void)
{
    printf("[1] 配置 / ABI / 分区\n");
    CHECK(bl_port_abi_version() == BL_PORT_ABI_VERSION, "ABI 版本一致");
    CHECK(bl_port_abi_version() == 0x0105U, "ABI = 0x0105（含诊断快照接口）");
    CHECK(BL_CHIP_IS_GD32 == 1, "目标芯片 GD32F407VGT6");
    CHECK(strcmp(BL_CHIP_NAME, "GD32F407VGT6") == 0, "芯片名 = GD32F407VGT6");
    CHECK((BL_BOARD_PLLM == 4U) && (BL_BOARD_PLLN == 168U), "PLL 4/168（VCO 输入 2 MHz）");
    CHECK(BL_BOARD_USE_LED == BL_USE_INDICATOR, "指示灯开关与总开关一致");
    CHECK(bl_can_channel_count() == 2U, "F407 两路 CAN");
    CHECK(bl_flash_prog_gran() == 4U, "编程粒度 4 B");
    CHECK(bl_flash_erase_gran(BL_APP_START_ADDR) == (128U * 1024U), "APP 扇区 128 KB");
    CHECK(bl_flash_erase_gran(BL_APP_INFO_ADDR) == (16U * 1024U), "APP_INFO 扇区 16 KB (S2)");
    CHECK(bl_flash_erase_gran(BL_OTA_INFO_ADDR) == (16U * 1024U), "OTA_INFO 扇区 16 KB (S3)");
    CHECK(bl_flash_erase_gran(BL_RESERVED4_ADDR) == (64U * 1024U), "预留 S4 扇区 64 KB");
    CHECK(BL_BOOT_SIZE == (32U * 1024U), "BOOT 32 KB (S0~S1)");
    CHECK(BL_APP_INFO_ADDR == 0x08008000U, "APP_INFO = 0x08008000");
    CHECK(BL_OTA_INFO_ADDR == 0x0800C000U, "OTA_INFO = 0x0800C000");
    CHECK((BL_APP_START_ADDR == 0x08020000U) && (BL_APP_MAX_SIZE == (384U * 1024U)),
          "APP 地址/容量保持不变");
    CHECK(BL_CAN_BAUD == 250000UL, "250 kbps");
    CHECK(BL_CAN_SAMPLE_POINT_Q8 == 224U, "采样点 87.5%");
    CHECK(BL_NODE_ID_ADDR == 0x08007FF8U, "Node_ID 保留区地址");
    CHECK((BL_NODE_ID_ADDR % 8U) == 0U, "Node_ID 8 B 对齐");
    CHECK(BL_BOARD_APB1_CLK_HZ == BL_CAN_APB1_CLK_HZ, "板级 APB1 与位时间基准一致");

    {
        const blPartition_t *p;
        uint8_t i;
        uint32_t total = 0U;
        for (i = 0U; i < (uint8_t)BL_PART_COUNT; i++) {
            p = bl_flash_partition((blPartitionId_t)i);
            CHECK(p != NULL, "分区表项非空");
            if (p != NULL) { total += p->size; }
        }
        CHECK(total == BL_CHIP_FLASH_SIZE, "分区总大小 = 1 MB");
        p = bl_flash_partition(BL_PART_BOOT);
        CHECK((p != NULL) && (p->writable == 0U), "BOOT 分区不可写");
        p = bl_flash_partition(BL_PART_OTA_BANK);
        CHECK((p != NULL) && (p->writable == 1U), "OTA_BANK 可写");
        p = bl_flash_partition(BL_PART_RESERVED_4);
        CHECK((p != NULL) && (p->writable == 0U), "预留 S4 不可写");
        p = bl_flash_partition(BL_PART_RESERVED_11);
        CHECK((p != NULL) && (p->writable == 0U), "预留 S11 不可写");
        p = bl_flash_partition(BL_PART_OTA_INFO);
        CHECK((p != NULL) && (p->base == 0x0800C000U), "OTA_INFO 分区落在 S3");
    }

    {
        blErasePlan_t plan;
        CHECK(bl_flash_make_erase_plan(BL_OTA_START_ADDR, BL_OTA_BANK_SIZE, &plan) == BL_MAP_OK,
              "OTA_BANK 擦除计划");
        CHECK((plan.first == 8U) && (plan.last == 10U) && (plan.count == 3U),
              "OTA_BANK = S8~S10");
        CHECK((bl_flash_make_erase_plan(BL_BOOT_START_ADDR, 1U, &plan) == BL_MAP_OK) &&
              (plan.first == 0U), "BOOT 区擦除计划由 bl_port.c 拒绝");
        CHECK(bl_flash_check_range(BL_APP_START_ADDR, BL_APP_MAX_SIZE, BL_PART_APP) == BL_MAP_OK,
              "APP 区范围检查");
    }
    CHECK(bl_flash_map_self_check() == BL_MAP_OK, "扇区/分区表自检");
    CHECK(bl_crc_self_test(), "CRC32/MPEG-2 自检");
    CHECK(bl_sys_is_valid_sp(0x20020000U), "栈顶合法");
    CHECK(!bl_sys_is_valid_sp(0x20000000U), "SRAM 基址非法");
    CHECK(!bl_sys_is_valid_sp(0x10010000U), "CCM RAM 地址非法");
}

static void test_node_id(int mapped)
{
    printf("[2] 出厂 Node_ID 固化区\n");
    if (!mapped) { return; }
    {
        volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)BL_NODE_ID_ADDR;
        p[0] = 0x44U; p[1] = 0x4EU; p[2] = 0x4CU; p[3] = 0x42U;  /* 'BLND' 小端 */
        p[4] = 3U; p[5] = 0xFFU; p[6] = 0xFFU; p[7] = 0xFFU;
    }
    CHECK(bl_sys_get_node_id() == 3U, "magic 正确时读出 Node_ID=3");
    CHECK(bl_can_proto_init(), "协议层初始化需有效 Node_ID");
    {
        volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)BL_NODE_ID_ADDR;
        p[0] = 0x00U;
        CHECK(bl_sys_get_node_id() == BL_NODE_ID_DEFAULT, "magic 损坏时回落默认 Node_ID");
        p[0] = 0x44U; p[4] = 9U;
        CHECK(bl_sys_get_node_id() == BL_NODE_ID_DEFAULT, "nodeId 越界时回落默认 Node_ID");
        p[0] = 0xFFU; p[1] = 0xFFU; p[2] = 0xFFU; p[3] = 0xFFU;
        p[4] = 0xFFU; p[5] = 0xFFU; p[6] = 0xFFU; p[7] = 0xFFU;
        CHECK(bl_sys_get_node_id() == BL_NODE_ID_DEFAULT, "保留区全 0xFF 时回落默认 Node_ID");
        CHECK(bl_can_proto_init(), "免注入时协议层初始化成功（握手能力不丢失）");
        /* 恢复出厂值供后续用例使用 */
        p[0] = 0x44U; p[1] = 0x4EU; p[2] = 0x4CU; p[3] = 0x42U;
        p[4] = 3U; p[5] = 0xFFU; p[6] = 0xFFU; p[7] = 0xFFU;
        CHECK(bl_sys_get_node_id() == 3U, "恢复出厂值后仍读出 3");
    }
}

/** 免注入（保留区全 0xFF）时，默认值必须支撑完整的握手 + 绑定 + 单播收发链 */
static void test_fallback(int mapped)
{
    volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)BL_NODE_ID_ADDR;
    blCanCh_t ch;
    blCanFrame_t frame;
    uint8_t enumData[8] = { 0x01U, '@', 'V', 'K', 'E', 'E', 'N', 0x00U };
    uint8_t query[2]    = { 0x03U, 0x00U };
    uint32_t lastEnable = 0U;
    uint32_t i;

    printf("[3b] Node_ID 丢失兜底：免注入仍可握手 / 绑定 / 单播\n");
    if (!mapped) { return; }
    for (i = 0U; i < BL_NODE_ID_CFG_SIZE; i++) { p[i] = 0xFFU; }
    CHECK(BL_NODE_ID_FALLBACK_ENABLE == 1, "兜底开关默认开启");
    CHECK(bl_sys_get_node_id() == BL_NODE_ID_DEFAULT, "免注入使用默认 Node_ID");

    stub_reset();
    hcan1.Instance = CAN1;   /* 回调按 Instance 判定到达通道 */
    hcan2.Instance = CAN2;
    CHECK(bl_can_proto_init(), "免注入 Bootloader 协议初始化成功");
    CHECK(bl_can_node_id() == BL_NODE_ID_DEFAULT, "协议层 nodeId = 默认值");
    for (i = 0U; i < stub_filter_cnt && i < 128U; i++) {
        if (stub_filters[i].FilterActivation == CAN_FILTER_ENABLE) {
            lastEnable = i;
        }
    }
    CHECK((stub_filters[lastEnable].FilterIdHigh >> 5U) == BL_ID_BROADCAST,
          "免注入仍放行 0x09F 广播");
    CHECK((stub_filters[lastEnable].FilterIdLow >> 5U) == BL_ID_PC2DEV(BL_NODE_ID_DEFAULT),
          "免注入放行 PC2DEV(默认)");
    CHECK((stub_filters[lastEnable].FilterMaskIdHigh >> 5U) == BL_ID_DATA(BL_NODE_ID_DEFAULT),
          "免注入放行 DATA(默认)");

    stub_can_inject(&hcan1, BL_ID_BROADCAST, 8U, enumData);
    HAL_CAN_IRQHandler(&hcan1);
    CHECK(bl_can_poll(&ch, &frame) == BL_OK, "免注入仍能收到 0x01 拦截帧");
    CHECK(ch == BL_CAN_CH1, "回填通道 CAN1");
    CHECK(bl_can_bind(BL_CAN_CH1) == BL_OK, "免注入仍能绑定通道");

    stub_can_inject(&hcan1, BL_ID_PC2DEV(BL_NODE_ID_DEFAULT), 2U, query);
    HAL_CAN_IRQHandler(&hcan1);
    CHECK(bl_can_recv(&frame) == BL_OK, "免注入仍能收到单播 0x03");
    CHECK(frame.id == BL_ID_PC2DEV(BL_NODE_ID_DEFAULT), "单播 ID 与默认值一致");
    CHECK(bl_can_send(BL_ID_DEV2PC(BL_NODE_ID_DEFAULT), query, 2U) == BL_OK,
          "免注入仍能按默认 ID 回帧");
    CHECK(stub_tx_id == BL_ID_DEV2PC(BL_NODE_ID_DEFAULT), "回帧 DEV2PC(默认) 正确");
    (void)bl_can_deinit(BL_CAN_CH1);
}

static void test_can(int mapped)
{
    blCanCh_t ch;
    blCanFrame_t frame;
    uint8_t data[8] = { 0x01U, '@', 'V', 'K', 'E', 'E', 'N', 0x00U };
    uint8_t out[8]  = { 0x11U, 0x22U, 0x03U };
    uint32_t i;
    uint32_t enabledIds[8];
    uint32_t enabledCnt = 0U;

    printf("[3] CAN 监听 → 绑定 → 收发（I-04）\n");
    stub_reset();
    CHECK(bl_can_open_all() == BL_OK, "两路 CAN 打开");
    CHECK(bl_can_get_active() == BL_CAN_CH_NONE, "绑定前无活动通道");
    CHECK(bl_can_send(0x09FU, out, 3U) == BL_ERR_NOT_BOUND, "绑定前发送被拒绝");
    CHECK(bl_can_recv(&frame) == BL_ERR_NOT_BOUND, "绑定前接收被拒绝");

    /* open_all 后仅 0x09F 过滤器处于 ENABLE */
    for (i = 0U; i < stub_filter_cnt && i < 128U; i++) {
        if (stub_filters[i].FilterActivation == CAN_FILTER_ENABLE) {
            enabledIds[enabledCnt++] = (uint32_t)(stub_filters[i].FilterIdHigh >> 5U);
        }
    }
    CHECK(enabledCnt == 2U, "两路各 1 个启用过滤器");
    for (i = 0U; i < enabledCnt; i++) {
        CHECK(enabledIds[i] == BL_ID_BROADCAST, "监听阶段只放行 0x09F");
    }

    /* CAN2 上收到 0x01 → poll 回填 CH2 */
    stub_can_inject(&hcan2, BL_ID_BROADCAST, 8U, data);
    HAL_CAN_IRQHandler(&hcan2);
    CHECK(bl_can_poll(&ch, &frame) == BL_OK, "poll 收到广播帧");
    CHECK(ch == BL_CAN_CH2, "回填到达通道 CAN2");
    CHECK(frame.data[0] == BL_CMD_TERMINATE, "帧为 0x01 拦截命令");

    /* bl_can_bind() 会读取 0x08007FF8 的 Node_ID，需 Flash 映射成功 */
    if (!mapped) {
        printf("  [WARN] 未映射 Flash，跳过绑定/收发断言\n");
        return;
    }
    CHECK(bl_can_bind(BL_CAN_CH2) == BL_OK, "绑定 CAN2");
    CHECK(bl_can_get_active() == BL_CAN_CH2, "活动通道 = CAN2");
    CHECK(bl_can_bind(BL_CAN_CH2) == BL_OK, "重复绑定同通道幂等");
    CHECK(bl_can_bind(BL_CAN_CH1) == BL_ERR_PARAM, "会话内不得换通道");

    /* 绑定后过滤器 = 0x09F + PC2DEV(3) + DATA(3) */
    {
        uint32_t lastEnable = 0U;
        for (i = 0U; i < stub_filter_cnt && i < 128U; i++) {
            if (stub_filters[i].FilterActivation == CAN_FILTER_ENABLE) {
                lastEnable = i;
            }
        }
        CHECK((stub_filters[lastEnable].FilterIdHigh >> 5U) == BL_ID_BROADCAST, "ID1 = 0x09F");
        CHECK((stub_filters[lastEnable].FilterIdLow >> 5U) == BL_ID_PC2DEV(3U), "ID2 = PC2DEV(3)");
        CHECK((stub_filters[lastEnable].FilterMaskIdHigh >> 5U) == BL_ID_DATA(3U), "ID3 = DATA(3)");
        CHECK(stub_filters[lastEnable].FilterMode == CAN_FILTERMODE_IDLIST, "IDLIST 模式");
        CHECK(stub_filters[lastEnable].FilterBank == BL_CAN2_FILTER_BANK_START,
              "CAN2 使用 bank 14");
    }

    CHECK(bl_can_send(BL_ID_DEV2PC(3U), out, 3U) == BL_OK, "绑定后可发送");
    CHECK((stub_tx_cnt > 0U) && (stub_tx_id == BL_ID_DEV2PC(3U)) && (stub_tx_dlc == 3U),
          "发送 ID/DLC 正确");
    CHECK(memcmp(stub_tx_data, out, 3U) == 0, "发送数据正确");
    CHECK(bl_can_send(BL_ID_DEV2PC(3U), out, 1U) == BL_ERR_PARAM, "DLC<2 被拒绝");
    CHECK(bl_can_send(BL_ID_DEV2PC(3U), out, 9U) == BL_ERR_PARAM, "DLC>8 被拒绝");

    stub_can_inject(&hcan2, BL_ID_PC2DEV(3U), 4U, out);
    HAL_CAN_IRQHandler(&hcan2);
    CHECK(bl_can_recv(&frame) == BL_OK, "活动通道收帧");
    CHECK((frame.id == BL_ID_PC2DEV(3U)) && (frame.dlc == 4U), "帧 ID/DLC 正确");
    CHECK(bl_can_recv(&frame) == BL_ERR_NO_FRAME, "无帧返回 NO_FRAME");
    CHECK(bl_can_deinit(BL_CAN_CH2) == BL_OK, "通道反初始化");
    CHECK(bl_can_get_active() == BL_CAN_CH_NONE, "反初始化后无活动通道");
}

static void test_flash(int mapped)
{
    uint8_t w[48], r[48];
    uint32_t i;

    printf("[4] Flash 读写 / 擦除 / BOOT 保护\n");
    stub_reset();
    CHECK(bl_flash_write(BL_BOOT_START_ADDR, w, 4U) == BL_ERR_PARAM, "BOOT 区写被拒绝");
    CHECK(bl_flash_erase_bank(BL_BOOT_START_ADDR) == BL_ERR_PARAM, "BOOT 区擦被拒绝");
    if (!mapped) { return; }
    for (i = 0U; i < sizeof(w); i++) { w[i] = (uint8_t)(i * 7U + 3U); }

    CHECK(BL_FLASH_SECTOR_CODE(8) == 8U, "HAL 扇区编码 = n（非 n<<3，真机擦除必需）");
    CHECK(bl_flash_erase_bank(BL_OTA_START_ADDR) == BL_OK, "擦除 OTA_BANK");
    CHECK((stub_erase_cnt > 0U) && (stub_erase_first == 8U) &&
          (stub_erase_last == 10U) && (stub_erase_nb == 3U), "擦除 S8~S10 三个扇区");
    CHECK(bl_flash_write(BL_OTA_START_ADDR, w, (uint32_t)sizeof(w)) == BL_OK, "写入 48 B 块");
    CHECK(stub_prog_cnt == 12U, "4 B 粒度共 12 次编程");
    CHECK(bl_flash_read(BL_OTA_START_ADDR, r, (uint32_t)sizeof(r)) == BL_OK, "回读 48 B");
    CHECK(memcmp(w, r, sizeof(w)) == 0, "写入/回读一致");
    CHECK(bl_flash_write(BL_OTA_START_ADDR + 1U, w, 4U) == BL_ERR_PARAM,
          "非对齐地址被拒绝");
    CHECK(bl_flash_erase_bank(BL_APP_START_ADDR) == BL_OK, "搬运前擦除 APP 区");
    CHECK((stub_erase_first == 5U) && (stub_erase_last == 7U), "擦除 S5~S7");
}

static void test_board(void)
{
    printf("[5] 板级初始化参数（复刻 main.c 序列）\n");
    /* 直接调用 SDK 中的 MSP 回调，验证引脚/时钟/NVIC 配置链路 */
    /* 模拟上电默认 SLEEP 态，验证 MSP 回调确实清了 MCR.SLEEP（真机握手修复点） */
    g_can1.MCR = CAN_MCR_SLEEP;
    g_can2.MCR = CAN_MCR_SLEEP;
    hcan1.Instance = CAN1;
    HAL_CAN_MspInit(&hcan1);
    hcan2.Instance = CAN2;
    HAL_CAN_MspInit(&hcan2);
    CHECK((g_can1.MCR & CAN_MCR_SLEEP) == 0U, "CAN1 已退出 SLEEP");
    CHECK((g_can2.MCR & CAN_MCR_SLEEP) == 0U, "CAN2 已退出 SLEEP");
    CHECK(stub_gpio_init_cnt == 4U, "两路 CAN 各初始化 RX/TX 引脚");
    CHECK((stub_nvic_enabled[0] == 1U) && (stub_nvic_enabled[1] == 1U),
          "CAN1_RX0 / CAN2_RX0 中断已使能");
    CHECK(BL_BOARD_CAN1_AF == GPIO_AF9_CAN1, "CAN1 复用 AF9");
    CHECK(BL_BOARD_CAN2_AF == GPIO_AF9_CAN2, "CAN2 复用 AF9");
    CHECK(BL_BOARD_CAN_RX_PREEMPT == 1U, "接收中断抢占优先级 1");
}

static void test_indicator(void)
{
#if (BL_USE_INDICATOR != 0)
    uint32_t i;

    printf("[6] 状态指示灯（BL_USE_INDICATOR=1）\n");
    stub_reset();
    bl_indicator_init();
    CHECK(stub_gpio_init_cnt == 1U, "指示灯 GPIO 初始化一次");
    CHECK(stub_gpio_last_pin == GPIO_PIN_2, "指示灯引脚 = PC2");
    CHECK(BL_BOARD_LED_PORT == GPIOC, "指示灯端口 = GPIOC");
    CHECK(bl_indicator_state() == BL_IND_BOOT, "初始图案 = BOOT");
    CHECK(bl_indicator_is_on() == 0U, "初始为灭");

    for (i = 0U; i < BL_BOARD_LED_HALF_BOOT; i++) { bl_indicator_tick(); }
    CHECK(bl_indicator_is_on() == 1U, "BOOT 半周期(500ms)后点亮");
    for (i = 0U; i < BL_BOARD_LED_HALF_BOOT; i++) { bl_indicator_tick(); }
    CHECK(bl_indicator_is_on() == 0U, "BOOT 整周期后熄灭");

    bl_sys_indicate(BL_IND_COMM);
    CHECK(bl_indicator_is_on() == 1U, "通信脉冲立即点亮");
    for (i = 0U; i < BL_BOARD_LED_PULSE_MS; i++) { bl_indicator_tick(); }
    CHECK(bl_indicator_is_on() == 0U, "40 ms 脉冲结束后熄灭");

    bl_sys_indicate(BL_IND_UPGRADING);
    CHECK(bl_indicator_state() == BL_IND_UPGRADING, "升级快闪图案");
    for (i = 0U; i < BL_BOARD_LED_HALF_UPGRADE; i++) { bl_indicator_tick(); }
    CHECK(bl_indicator_is_on() == 1U, "升级半周期(60ms)后点亮");
    bl_sys_indicate(BL_IND_COMM);
    CHECK(bl_indicator_state() == BL_IND_UPGRADING, "升级图案优先于通信脉冲");

    bl_sys_indicate(BL_IND_SUCCESS);
    CHECK(bl_indicator_is_on() == 1U, "升级完成常亮");
    for (i = 0U; i < 1000U; i++) { bl_indicator_tick(); }
    CHECK(bl_indicator_is_on() == 1U, "成功图案不随节拍翻转");

    bl_sys_indicate(BL_IND_ERROR);
    CHECK(bl_indicator_state() == BL_IND_ERROR, "故障急闪图案");
    bl_sys_indicate(BL_IND_OFF);
    CHECK(bl_indicator_is_on() == 0U, "跳转 APP 前熄灭");
    bl_sys_indicate((blIndState_t)BL_IND_MAX);
    CHECK(bl_indicator_state() == BL_IND_OFF, "非法状态被忽略");
#else
    uint32_t before, before_init;

    printf("[6] 状态指示灯（BL_USE_INDICATOR=0，编译期关闭）\n");
    CHECK(bl_indicator_state() == BL_IND_OFF, "关闭时状态为空图案");
    CHECK(bl_indicator_is_on() == 0U, "关闭时电平为灭");
    before      = stub_gpio_write_cnt;
    before_init = stub_gpio_init_cnt;
    bl_indicator_init();
    bl_indicator_tick();
    bl_sys_indicate(BL_IND_UPGRADING);
    CHECK(stub_gpio_write_cnt == before, "关闭时不产生任何 GPIO 写操作");
    CHECK(stub_gpio_init_cnt == before_init, "关闭时不初始化 GPIO");
#endif
}

static void test_diag(int mapped)
{
    uint8_t  blob[BL_PORT_DIAG_LEN];
    uint32_t u;

    printf("[3c] 诊断快照 bl_port_diag()（0x0E / 0x8E）\n");
    stub_reset();
    CHECK(bl_can_open_all() == BL_OK, "诊断前 CAN 打开");
    memset(blob, 0xAAU, sizeof(blob));
    bl_port_diag(blob);
    u = (uint32_t)blob[0] | ((uint32_t)blob[1] << 8U) |
        ((uint32_t)blob[2] << 16U) | ((uint32_t)blob[3] << 24U);
    CHECK(u == BL_BUILD_TAG, "构建标签可读取");
    CHECK(((uint32_t)blob[4] | ((uint32_t)blob[5] << 8U)) == BL_PORT_ABI_VERSION,
          "ABI 版本可读取");
    CHECK((blob[6] >= 1U) && (blob[6] <= 8U), "nodeId 有效且已兜底");
    CHECK(blob[7] == 0xFFU, "绑定前活动通道 = 0xFF");
    u = (uint32_t)blob[8] | ((uint32_t)blob[9] << 8U) |
        ((uint32_t)blob[10] << 16U) | ((uint32_t)blob[11] << 24U);
    CHECK((u & 1U) != 0U, "bank0 过滤器已激活");
    u = (uint32_t)blob[12] | ((uint32_t)blob[13] << 8U) |
        ((uint32_t)blob[14] << 16U) | ((uint32_t)blob[15] << 24U);
    CHECK((u & 1U) != 0U, "bank0 为 IDLIST 模式");
    u = (uint32_t)blob[16] | ((uint32_t)blob[17] << 8U) |
        ((uint32_t)blob[18] << 16U) | ((uint32_t)blob[19] << 24U);
    CHECK((u & 1U) == 0U, "bank0 为 16-bit 标度");
    u = (uint32_t)blob[24] | ((uint32_t)blob[25] << 8U) |
        ((uint32_t)blob[26] << 16U) | ((uint32_t)blob[27] << 24U);
    CHECK((u & 0xFFFFU) == (BL_ID_BROADCAST << 5U), "bank0 FR2 含 0x09F 广播");
    u = (uint32_t)blob[20] | ((uint32_t)blob[21] << 8U) |
        ((uint32_t)blob[22] << 16U) | ((uint32_t)blob[23] << 24U);
    CHECK((u & 0xFFFFU) != 0U, "bank0 FR1 含第 2 个 ID（非全 0）");
    CHECK((blob[28] & 1U) == 0U, "过滤器已退出 FINIT 初始化模式");
    if (!mapped) { printf("  [WARN] 未映射 Flash，跳过绑定后快照断言\n"); return; }
    CHECK(bl_can_bind(BL_CAN_CH1) == BL_OK, "诊断前绑定 CAN1");
    memset(blob, 0U, sizeof(blob));
    bl_port_diag(blob);
    CHECK(blob[7] == (uint8_t)BL_CAN_CH1, "快照活动通道随绑定更新");
}

int main(void)
{
    int mapped;

    printf("=== Bootloader_F407VG PC 集成自检 ===\n");
    mapped = map_flash();
    test_config();
    test_node_id(mapped);
    test_can(mapped);
    test_diag(mapped);
    test_fallback(mapped);
    test_flash(mapped);
    test_board();
    test_indicator();

    printf("\n结果: PASS=%d FAIL=%d\n", s_pass, s_fail);
    return (s_fail == 0) ? 0 : 1;
}
