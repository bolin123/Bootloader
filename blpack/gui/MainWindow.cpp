/**
 * @file    MainWindow.cpp
 * @brief   blpack GUI 单页实现
 * @note    objectName 与方案 §7 命名一致；所有动作委托 PackController（core 同源）。
 */
#include <QComboBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QFileDialog>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QApplication>

#include "MainWindow.h"

static const char *STYLE_OK =
    "QLabel { color: #1a7f37; font-weight: bold; }";
static const char *STYLE_BAD =
    "QLabel { color: #c0392b; font-weight: bold; }";
static const char *STYLE_PENDING =
    "QLabel { color: #8a6d3b; font-weight: bold; }";

MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent),
      cmbChip(0), spnNode(0), edtOutDir(0), btnOutDir(0), chkForce(0),
      chkFull(0), lblPlatform(0), lblNodeCross(0), edtBoot(0), btnBoot(0), btnInject(0),
      edtApp(0), btnApp(0), spnDevType(0), spnVerMaj(0), spnVerMin(0),
      edtSn(0), spnHw(0), btnPack(0), btnPackOnly(0),
      btnVerify(0), btnInfo(0), btnMerge(0), btnMergeVerify(0),
      lblState(0), edtFwPath(0), edtBootPath(0), edtMergePath(0),
      edtReceipt(0), edtResult(0)
{
    buildUi();
    setWindowTitle(QStringLiteral("blpack 1.0.0  通用 Bootloader 打包工具"));
    resize(1000, 760);
    if (!PackController::crcSelfTest()) {
        lblState->setText(QStringLiteral("CRC 自检向量未通过，拒绝打包"));
        lblState->setStyleSheet(STYLE_BAD);
        btnPack->setEnabled(false);
        btnPackOnly->setEnabled(false);
        btnInject->setEnabled(false);
    }
    refreshCrossPending();
}

MainWindow::~MainWindow()
{
}

void MainWindow::buildUi()
{
    QVBoxLayout *root = new QVBoxLayout(this);

    /* ---------- 共享参数 ---------- */
    QGroupBox *gbShared = new QGroupBox(QStringLiteral("共享参数（一次打包 = 一机一套，D-03 与 U-02 同源）"), this);
    gbShared->setObjectName(QStringLiteral("gbShared"));
    QGridLayout *gs = new QGridLayout(gbShared);

    cmbChip = new QComboBox(gbShared);
    cmbChip->setObjectName(QStringLiteral("cmbChip"));
    cmbChip->addItem(QStringLiteral("STM32F407VGT6 (f407vg)"), QStringLiteral("f407vg"));
    cmbChip->addItem(QStringLiteral("STM32F103RCT6 (f103rc)"), QStringLiteral("f103rc"));

    spnNode = new QSpinBox(gbShared);
    spnNode->setObjectName(QStringLiteral("spnNode"));
    spnNode->setRange(1, 8);
    spnNode->setValue(3);

    edtOutDir = new QLineEdit(gbShared);
    edtOutDir->setObjectName(QStringLiteral("edtOutDir"));
    edtOutDir->setPlaceholderText(QStringLiteral("三件套输出目录"));
    btnOutDir = new QPushButton(QStringLiteral("浏览…"), gbShared);
    btnOutDir->setObjectName(QStringLiteral("btnOutDir"));

    chkForce = new QCheckBox(QStringLiteral("允许覆盖已存在产物 (--force)"), gbShared);
    chkForce->setObjectName(QStringLiteral("chkForce"));

    lblPlatform = new QLabel(gbShared);
    lblPlatform->setObjectName(QStringLiteral("lblPlatform"));
    lblNodeCross = new QLabel(gbShared);
    lblNodeCross->setObjectName(QStringLiteral("lblNodeCross"));
    lblNodeCross->setWordWrap(true);

    gs->addWidget(new QLabel(QStringLiteral("芯片平台："), gbShared), 0, 0);
    gs->addWidget(cmbChip, 0, 1);
    gs->addWidget(new QLabel(QStringLiteral("Node_ID (1~8)："), gbShared), 0, 2);
    gs->addWidget(spnNode, 0, 3);
    gs->addWidget(new QLabel(QStringLiteral("输出目录："), gbShared), 1, 0);
    gs->addWidget(edtOutDir, 1, 1, 1, 3);
    gs->addWidget(btnOutDir, 1, 4);
    gs->addWidget(chkForce, 2, 1, 1, 4);
    gs->addWidget(lblPlatform, 3, 0, 1, 5);
    gs->addWidget(lblNodeCross, 4, 0, 1, 5);
    root->addWidget(gbShared);

    /* ---------- 两个分组 ---------- */
    QHBoxLayout *two = new QHBoxLayout();

    QGroupBox *gbBoot = new QGroupBox(QStringLiteral("① 出厂固化（D-03，boot-inject）"), this);
    gbBoot->setObjectName(QStringLiteral("gbBoot"));
    QGridLayout *gb = new QGridLayout(gbBoot);
    edtBoot = new QLineEdit(gbBoot);
    edtBoot->setObjectName(QStringLiteral("edtBoot"));
    edtBoot->setPlaceholderText(QStringLiteral("Bootloader .bin（长度须等于 Boot 区大小）"));
    btnBoot = new QPushButton(QStringLiteral("浏览…"), gbBoot);
    btnBoot->setObjectName(QStringLiteral("btnBoot"));
    btnInject = new QPushButton(QStringLiteral("仅注入 Boot 镜像"), gbBoot);
    btnInject->setObjectName(QStringLiteral("btnInject"));
    gb->addWidget(new QLabel(QStringLiteral("Boot bin："), gbBoot), 0, 0);
    gb->addWidget(edtBoot, 1, 0, 1, 2);
    gb->addWidget(btnBoot, 1, 2);
    gb->addWidget(btnInject, 2, 0, 1, 3);
    gb->addWidget(new QLabel(QStringLiteral("注入后可用 ST-Link 烧录；\n镜像长度与注入地址由所选平台决定（见上方）。"), gbBoot), 3, 0, 1, 3);
    gb->setRowStretch(4, 1);
    two->addWidget(gbBoot, 1);

    QGroupBox *gbFw = new QGroupBox(QStringLiteral("② 生成升级包（U-02，36 B 头 + bin）"), this);
    gbFw->setObjectName(QStringLiteral("gbFw"));
    QGridLayout *gf = new QGridLayout(gbFw);
    edtApp = new QLineEdit(gbFw);
    edtApp->setObjectName(QStringLiteral("edtApp"));
    edtApp->setPlaceholderText(QStringLiteral("APP .bin（fromelf --bin 产出）"));
    btnApp = new QPushButton(QStringLiteral("浏览…"), gbFw);
    btnApp->setObjectName(QStringLiteral("btnApp"));

    spnDevType = new QSpinBox(gbFw); spnDevType->setObjectName(QStringLiteral("spnDevType"));
    spnDevType->setRange(0, 12); spnDevType->setValue(5);
    spnDevType->setSpecialValueText(QStringLiteral("0 通配"));
    spnDevType->setToolTip(QStringLiteral("1~12 为旧协议有效型号；0 = 未知/通配，"
                                         "仅建议空片首次烧录，会写入 APP_INFO 使后续型号校验失效"));
    spnVerMaj = new QSpinBox(gbFw); spnVerMaj->setObjectName(QStringLiteral("spnVerMaj"));
    spnVerMaj->setRange(0, 255); spnVerMaj->setValue(1);
    spnVerMin = new QSpinBox(gbFw); spnVerMin->setObjectName(QStringLiteral("spnVerMin"));
    spnVerMin->setRange(0, 255); spnVerMin->setValue(2);
    edtSn = new QLineEdit(QStringLiteral("0"), gbFw);
    edtSn->setObjectName(QStringLiteral("edtSn"));
    edtSn->setToolTip(QStringLiteral("十六进制或十进制，例 0x1234"));
    spnHw = new QSpinBox(gbFw); spnHw->setObjectName(QStringLiteral("spnHw"));
    spnHw->setRange(0, 255); spnHw->setValue(0);

    btnPack = new QPushButton(QStringLiteral("一键生成一机一套"), gbFw);
    btnPack->setObjectName(QStringLiteral("btnPack"));
    btnPack->setDefault(true);
    btnPackOnly = new QPushButton(QStringLiteral("仅生成升级包"), gbFw);
    btnPackOnly->setObjectName(QStringLiteral("btnPackOnly"));
    QHBoxLayout *hb = new QHBoxLayout();
    hb->addWidget(btnPack);
    hb->addWidget(btnPackOnly);

    gf->addWidget(new QLabel(QStringLiteral("APP bin："), gbFw), 0, 0);
    gf->addWidget(edtApp, 0, 1, 1, 4);
    gf->addWidget(btnApp, 0, 5);
    gf->addWidget(new QLabel(QStringLiteral("DevType："), gbFw), 1, 0);
    gf->addWidget(spnDevType, 1, 1);
    gf->addWidget(new QLabel(QStringLiteral("版本 M.m："), gbFw), 1, 2);
    gf->addWidget(spnVerMaj, 1, 3);
    gf->addWidget(spnVerMin, 1, 4);
    gf->addWidget(new QLabel(QStringLiteral("SN："), gbFw), 2, 0);
    gf->addWidget(edtSn, 2, 1);
    gf->addWidget(new QLabel(QStringLiteral("HW_VER："), gbFw), 2, 2);
    gf->addWidget(spnHw, 2, 3);
    gf->addLayout(hb, 3, 0, 1, 6);
    gf->addWidget(new QLabel(QStringLiteral("版本号统一为 major.minor 两位；\n目标版本须 ≥ 当前版本，防回滚只比 major.minor。"), gbFw), 4, 0, 1, 6);
    gf->setRowStretch(5, 1);
    two->addWidget(gbFw, 2);
    root->addLayout(two);

    /* ---------- ③ 生产烧录合并镜像 ---------- */
    QGroupBox *gbMerge = new QGroupBox(
        QStringLiteral("③ 生产烧录合并镜像（Boot + APP_INFO A/B 槽头 + APP 区，从烧录基址一次写入）"), this);
    gbMerge->setObjectName(QStringLiteral("gbMerge"));
    QHBoxLayout *hm = new QHBoxLayout(gbMerge);
    btnMerge = new QPushButton(QStringLiteral("生成合并镜像 (merge)"), gbMerge);
    btnMerge->setObjectName(QStringLiteral("btnMerge"));
    btnMergeVerify = new QPushButton(QStringLiteral("校验合并镜像 (merge-verify)"), gbMerge);
    btnMergeVerify->setObjectName(QStringLiteral("btnMergeVerify"));
    chkFull = new QCheckBox(QStringLiteral("整片 Flash 镜像 (--full)"), gbMerge);
    chkFull->setObjectName(QStringLiteral("chkFull"));
    hm->addWidget(btnMerge);
    hm->addWidget(btnMergeVerify);
    hm->addWidget(chkFull);
    hm->addStretch(1);
    root->addWidget(gbMerge);

    /* ---------- 工具行 ---------- */
    QHBoxLayout *tools = new QHBoxLayout();
    btnVerify = new QPushButton(QStringLiteral("校验已有包 (verify)"), this);
    btnVerify->setObjectName(QStringLiteral("btnVerify"));
    btnInfo = new QPushButton(QStringLiteral("解析头信息 (info)"), this);
    btnInfo->setObjectName(QStringLiteral("btnInfo"));
    lblState = new QLabel(QStringLiteral("就绪 · CRC 自检通过"), this);
    lblState->setObjectName(QStringLiteral("lblState"));
    lblState->setStyleSheet(STYLE_OK);
    tools->addWidget(btnVerify);
    tools->addWidget(btnInfo);
    tools->addStretch(1);
    tools->addWidget(lblState);
    root->addLayout(tools);

    /* ---------- 结果区 ---------- */
    QGroupBox *gbOut = new QGroupBox(QStringLiteral("结果与产物"), this);
    gbOut->setObjectName(QStringLiteral("gbOut"));
    QGridLayout *go = new QGridLayout(gbOut);
    edtFwPath = new QLineEdit(gbOut);    edtFwPath->setReadOnly(true);
    edtBootPath = new QLineEdit(gbOut);  edtBootPath->setReadOnly(true);
    edtMergePath = new QLineEdit(gbOut); edtMergePath->setReadOnly(true);
    edtReceipt = new QLineEdit(gbOut);   edtReceipt->setReadOnly(true);
    edtFwPath->setObjectName(QStringLiteral("edtFwPath"));
    edtBootPath->setObjectName(QStringLiteral("edtBootPath"));
    edtMergePath->setObjectName(QStringLiteral("edtMergePath"));
    edtReceipt->setObjectName(QStringLiteral("edtReceipt"));
    edtResult = new QPlainTextEdit(gbOut);
    edtResult->setObjectName(QStringLiteral("edtResult"));
    edtResult->setReadOnly(true);
    edtResult->setMaximumBlockCount(2000);
    QFont mono(QStringLiteral("Consolas"), 9);
    mono.setStyleHint(QFont::TypeWriter);
    edtResult->setFont(mono);
    go->addWidget(new QLabel(QStringLiteral("升级包："), gbOut), 0, 0);
    go->addWidget(edtFwPath, 0, 1);
    go->addWidget(new QLabel(QStringLiteral("Boot镜像："), gbOut), 1, 0);
    go->addWidget(edtBootPath, 1, 1);
    go->addWidget(new QLabel(QStringLiteral("合并镜像："), gbOut), 2, 0);
    go->addWidget(edtMergePath, 2, 1);
    go->addWidget(new QLabel(QStringLiteral("回执："), gbOut), 3, 0);
    go->addWidget(edtReceipt, 3, 1);
    go->addWidget(edtResult, 4, 0, 1, 2);
    root->addWidget(gbOut, 1);

    /* ---------- 信号 ---------- */
    connect(cmbChip, SIGNAL(currentIndexChanged(int)), this, SLOT(onChipChanged(int)));
    connect(spnNode, SIGNAL(valueChanged(int)), this, SLOT(onNodeChanged(int)));
    connect(btnOutDir, SIGNAL(clicked()), this, SLOT(onBrowseOut()));
    connect(btnBoot, SIGNAL(clicked()), this, SLOT(onBrowseBoot()));
    connect(btnApp, SIGNAL(clicked()), this, SLOT(onBrowseApp()));
    connect(btnPack, SIGNAL(clicked()), this, SLOT(onPack()));
    connect(btnPackOnly, SIGNAL(clicked()), this, SLOT(onPackOnly()));
    connect(btnInject, SIGNAL(clicked()), this, SLOT(onInject()));
    connect(btnVerify, SIGNAL(clicked()), this, SLOT(onVerify()));
    connect(btnInfo, SIGNAL(clicked()), this, SLOT(onInfo()));
    connect(btnMerge, SIGNAL(clicked()), this, SLOT(onMerge()));
    connect(btnMergeVerify, SIGNAL(clicked()), this, SLOT(onMergeVerify()));
    onChipChanged(0);
}

PackParams MainWindow::collect(bool withBoot) const
{
    PackParams p;
    p.chip       = cmbChip->currentData().toString();
    p.nodeId     = spnNode->value();
    p.devType    = spnDevType->value();
    p.verMajor   = spnVerMaj->value();
    p.verMinor   = spnVerMin->value();
    p.hwVer      = spnHw->value();
    bool conv = false;
    quint32 sn = edtSn->text().trimmed().toUInt(&conv, 0);
    p.sn         = conv ? sn : 0UL;
    p.appPath    = edtApp->text().trimmed();
    p.bootPath   = edtBoot->text().trimmed();
    p.outDir     = edtOutDir->text().trimmed();
    p.force      = chkForce->isChecked();
    p.fullChip   = chkFull->isChecked();
    p.withBoot   = withBoot;
    return p;
}

void MainWindow::refreshCrossPending()
{
    const QString chip = cmbChip->currentData().toString();
    const int node = spnNode->value();
    lblPlatform->setText(PackController::platformText(chip));
    lblNodeCross->setText(QStringLiteral("待打包：nodeId=%1 将同时写入包头 offset 22 与 Boot 镜像注入区；打包后回读两处并显示一致性")
                          .arg(node));
    lblNodeCross->setStyleSheet(STYLE_PENDING);
}

void MainWindow::onChipChanged(int)
{
    refreshCrossPending();
}

void MainWindow::onNodeChanged(int)
{
    refreshCrossPending();
}

void MainWindow::onBrowseOut()
{
    QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("选择三件套输出目录"),
                                                   edtOutDir->text());
    if (!d.isEmpty()) { edtOutDir->setText(QDir::toNativeSeparators(d)); }
}

void MainWindow::onBrowseBoot()
{
    QString f = QFileDialog::getOpenFileName(this, QStringLiteral("选择 Bootloader bin"),
                                              QString(), QStringLiteral("Binary (*.bin);;All (*.*)"));
    if (!f.isEmpty()) { edtBoot->setText(QDir::toNativeSeparators(f)); }
}

void MainWindow::onBrowseApp()
{
    QString f = QFileDialog::getOpenFileName(this, QStringLiteral("选择 APP bin"),
                                              QString(), QStringLiteral("Binary (*.bin);;All (*.*)"));
    if (!f.isEmpty()) { edtApp->setText(QDir::toNativeSeparators(f)); }
}

void MainWindow::showOutcome(const PackOutcome &out)
{
    QString text;
    text += out.message;
    if (!out.report.isEmpty())     { text += QStringLiteral("\n\n── 36 B 头字段 ──\n") + out.report; }
    if (!out.hostCheck.isEmpty())  { text += QStringLiteral("\n\n── 上位机解析自检 ──\n") + out.hostCheck; }
    if (!out.nodeCross.isEmpty())  { text += QStringLiteral("\n\n── D-03 nodeId 交叉 ──\n") + out.nodeCross; }
    if (!out.layout.isEmpty())     { text += QStringLiteral("\n\n── 合并镜像地址布局 ──\n") + out.layout; }
    edtResult->setPlainText(text);

    edtFwPath->setText(out.fwPath);
    edtBootPath->setText(out.bootPath);
    edtMergePath->setText(out.mergePath);
    edtReceipt->setText(out.receipt);

    lblState->setText(out.ok ? QStringLiteral("完成 · 上位机解析自检通过")
                             : QStringLiteral("失败 · 码 %1").arg(out.code));
    lblState->setStyleSheet(out.ok ? STYLE_OK : STYLE_BAD);

    if (!out.nodeCross.isEmpty()) {
        lblNodeCross->setText(out.nodeCross);
        lblNodeCross->setStyleSheet(out.nodeOk ? STYLE_OK : STYLE_BAD);
    }
}

void MainWindow::onPack()
{
    showOutcome(PackController::pack(collect(true)));
}

void MainWindow::onPackOnly()
{
    showOutcome(PackController::pack(collect(false)));
}

void MainWindow::onInject()
{
    PackParams p = collect(false);
    QString in = p.bootPath;
    if (in.isEmpty()) {
        lblState->setText(QStringLiteral("请先选择 Bootloader bin"));
        lblState->setStyleSheet(STYLE_BAD);
        return;
    }
    if (p.outDir.isEmpty()) {
        lblState->setText(QStringLiteral("请先选择输出目录"));
        lblState->setStyleSheet(STYLE_BAD);
        return;
    }
    QString name = QStringLiteral("BL_%1_node%2.bin").arg(p.chip).arg(p.nodeId);
    showOutcome(PackController::inject(p, in, QDir(p.outDir).filePath(name)));
}

void MainWindow::onVerify()
{
    QString f = QFileDialog::getOpenFileName(this, QStringLiteral("选择要校验的升级包"),
                                             edtOutDir->text(), QStringLiteral("Binary (*.bin);;All (*.*)"));
    if (f.isEmpty()) { return; }
    showOutcome(PackController::verify(QDir::toNativeSeparators(f),
                                       cmbChip->currentData().toString(), true));
}

void MainWindow::onInfo()
{
    QString f = QFileDialog::getOpenFileName(this, QStringLiteral("选择要解析的升级包"),
                                             edtOutDir->text(), QStringLiteral("Binary (*.bin);;All (*.*)"));
    if (f.isEmpty()) { return; }
    showOutcome(PackController::verify(QDir::toNativeSeparators(f),
                                       cmbChip->currentData().toString(), false));
}

void MainWindow::onMerge()
{
    showOutcome(PackController::merge(collect(false)));
}

void MainWindow::onMergeVerify()
{
    QString f = QFileDialog::getOpenFileName(this, QStringLiteral("选择要校验的合并镜像"),
                                             edtOutDir->text(), QStringLiteral("Binary (*.bin);;All (*.*)"));
    if (f.isEmpty()) { return; }
    showOutcome(PackController::mergeVerify(QDir::toNativeSeparators(f),
                                            cmbChip->currentData().toString(),
                                            spnNode->value()));
}
