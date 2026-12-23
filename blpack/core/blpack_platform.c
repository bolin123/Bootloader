#include <string.h>
#include "blpack_platform.h"
#include "blpack_image.h"

static const bpPlatformInfo_t s_plat[BP_PLAT_COUNT] = {
    {
        "f407vg", "STM32F407VGT6",
        0x08000000UL, 1024UL * 1024UL,
        32UL * 1024UL,       /* BOOT: S0~S1 */
        0x00008000UL,        /* APP_INFO: S2, 相对 flashBase 偏移 */
        16UL * 1024UL,       /* APP_INFO 16 KB, A/B 槽各 8 KB */
        0x08020000UL,        /* APP 起始地址不变 */
        384UL * 1024UL,
        0x08007FF8UL         /* bootSize - 8 */
    },
    {
        "f103rc", "STM32F103RCT6",
        0x08000000UL, 256UL * 1024UL,
        32UL * 1024UL,
        0x00008000UL,        /* APP_INFO 紧随 BOOT */
        8UL * 1024UL,        /* = loadAddr - flashBase - bootSize */
        0x0800A000UL,
        108UL * 1024UL,
        0x08007FF8UL   /* 推导值：bootSize - BP_NODE_ID_CFG_SIZE */
    }
};

bool bp_platform_parse(const char *key, bpPlatform_t *out)
{
    int i;

    if ((key == NULL) || (out == NULL)) {
        return false;
    }
    for (i = 0; i < (int)BP_PLAT_COUNT; i++) {
        if (strcmp(key, s_plat[i].key) == 0) {
            *out = (bpPlatform_t)i;
            return true;
        }
    }
    return false;
}

const bpPlatformInfo_t *bp_platform_info(bpPlatform_t p)
{
    if (((int)p < 0) || ((int)p >= (int)BP_PLAT_COUNT)) {
        return NULL;
    }
    return &s_plat[(int)p];
}

uint32_t bp_platform_cfg_offset(bpPlatform_t p)
{
    const bpPlatformInfo_t *i = bp_platform_info(p);

    if (i == NULL) {
        return 0U;
    }
    return i->bootSize - BP_NODE_ID_CFG_SIZE;
}
