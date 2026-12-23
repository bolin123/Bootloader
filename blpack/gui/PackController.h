/**
 * @file    PackController.h
 * @brief   GUI 与 CLI 共用 blpack/core 的薄封装（方案 v1.0 §2/§9 P2）
 * @note    纯 C++ 无 Q_OBJECT / 无 UI 依赖，便于 Qt 控制台测试直接调用。
 *          所有动作经 core 的 C API，参数与防呆链和 blpack_cli 完全同源；
 *          输出自检额外调用上位机 BootloaderTool/src/FirmwarePackage.cpp。
 */
#ifndef PACK_CONTROLLER_H
#define PACK_CONTROLLER_H

#include <QString>

/** 表单参数（对应 CLI 的 --chip/--node/--devtype/--ver/--sn/--hw/--app/--boot/--out/--force） */
struct PackParams {
    QString chip;            /* "f407vg" / "f103rc" */
    int     nodeId;          /* 1~8 */
    int     devType;         /* 0~12，0=通配/未知 */
    int     verMajor, verMinor;   /* 版本号只有两段 */
    quint32 sn;
    int     hwVer;
    QString appPath;
    QString bootPath;       /* 空 = 不做 Boot 注入 */
    QString outDir;
    bool    force;
    bool    fullChip;        /* merge 的 --full：输出整个 flashSize */
    bool    withBoot;        /* false = 仅生成升级包（等价于 CLI 不带 --boot） */
    PackParams();
};

/** 一次动作的完整结果，供结果区展示与测试断言 */
struct PackOutcome {
    bool    ok;
    int     code;            /* bpStatus_t，同时是 CLI 退出码 */
    QString message;         /* 成功摘要 / 失败原因 */
    QString fwPath;
    QString bootPath;
    QString receipt;
    QString report;          /* 36 B 头字段逐项文本 */
    QString hostCheck;      /* 上位机 FirmwarePackage::load() 自检结论 */
    bool    hostOk;
    QString nodeCross;      /* 镜像 / 包头 / 输入三处 nodeId 一致性 */
    bool    nodeOk;
    QString mergePath;      /* 生产烧录合并镜像路径 */
    QString layout;         /* 合并镜像地址布局报告 */
    PackOutcome();
};

class PackController
{
public:
    /** core 与上位机两份 CRC 自检向量（0x0376E6E7 / 0x29B1） */
    static bool crcSelfTest();

    /** 一次打包 = 一机一套（升级包 + [Boot 镜像] + 回执） */
    static PackOutcome pack(const PackParams &p);

    /** 仅出厂固化：boot-inject */
    static PackOutcome inject(const PackParams &p, const QString &inPath,
                              const QString &outPath);

    /** 校验已有包：strict=true 为 verify（按平台），false 为 info（宽松） */
    static PackOutcome verify(const QString &path, const QString &chip, bool strict);

    /** 生产烧录合并镜像：Boot + APP_INFO(A/B 槽头) + APP 区，产物落在 p.outDir */
    static PackOutcome merge(const PackParams &p);

    /** 回读校验已有合并镜像 */
    static PackOutcome mergeVerify(const QString &path, const QString &chip, int nodeId);

    /** 平台信息文本（注入地址/APP 容量/loadAddr），随 chip 变化刷新界面 */
    static QString platformText(const QString &chip);

private:
    /** 用上位机真实解析器加载产物，逐字段核对；避免 core「自己生成自己校验」 */
    static bool hostSelfCheck(const QString &pkgPath, const PackParams *p,
                              QString *text, QString *err);
    static void fillReport(const char *path, const char *chip, PackOutcome *out);
    static QString statusLine(int code, const QString &detail);
};

#endif /* PACK_CONTROLLER_H */
