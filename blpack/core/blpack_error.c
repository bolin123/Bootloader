#include "blpack_error.h"

const char *bp_status_text(bpStatus_t st)
{
    switch (st) {
    case BP_OK:         return "成功";
    case BP_ERR_USAGE:  return "参数/用法错误";
    case BP_ERR_INPUT:  return "输入文件错误";
    case BP_ERR_META:   return "元数据非法";
    case BP_ERR_CRC:    return "CRC/长度不一致";
    case BP_ERR_INJECT: return "注入区冲突";
    case BP_ERR_VERIFY: return "产物回读校验失败";
    case BP_ERR_OUTPUT: return "输出写入失败";
    default:            return "未知错误";
    }
}
