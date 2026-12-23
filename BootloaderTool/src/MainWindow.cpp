/**
 * @file    MainWindow.cpp
 * @brief   完整主界面实现（P2~P4）
 * @note    单页四区 + 诊断 Tab；控件 objectName 与方案 §3.2 一致。
 *          UI 线程只做展示与命令投递，协议/定时全部在 CanWorker 线程。
 */
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QGroupBox>
#include <QProgressBar>
#include <QCheckBox>
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QStatusBar>
#include <QSignalBlocker>
#include <QMetaType>
#include "MainWindow.h"
#include "CanWorker.h"
#include "DiagWidget.h"
#include "LogModel.h"
#include "FirmwarePackage.h"
#include "Crc32.h"
#include "ProtoDefs.h"

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      cbDevice(0), cbChannel(0), btnScan(0), btnConnect(0), lblBaud(0), lblCanState(0),
      edtPkgPath(0), btnBrowse(0), grpPkgInfo(0),
      lblNodeId(0), lblDevType(0), lblVer(0), lblFwSize(0), lblCrc32(0),
      lblLoadAddr(0), lblPkgCheck(0), tblDevices(0), btnRefresh(0), btnQueryInfo(0), btnDiag(0),
      lblHint(0), progressBar(0), lblMetricBlocks(0), lblMetricRate(0),
      lblMetricRetry(0), lblMetricEta(0), lblDetail(0), lblToken(0),
      txtLog(0), btnStart(0), btnAbort(0), btnRehandshake(0),
      chkRawFrame(0), btnExportLog(0), btnClearLog(0), tabs(0), diag(0),
      m_worker(0), m_ctrl(0), m_log(0), m_pkgUi(0),
      m_connected(false), m_state(0), m_pkgCheckOk(false), m_rollbackWarn(false),
      m_selectedNodeId(0), m_curVerKnown(false), m_curMaj(0), m_curMin(0),
      m_countdown(0), m_hbCount(0),
      m_token(0U), m_nodeId(0U)
{
    qRegisterMetaType<QList<bool> >("QList<bool>");
    qRegisterMetaType<QList<int> >("QList<int>");
    qRegisterMetaType<QStringList>("QStringList");
    qRegisterMetaType<QList<DeviceRow> >("QList<DeviceRow>");

    m_log   = new LogModel(this);
    m_pkgUi = new FirmwarePackage();

    buildUi();

    m_worker = new CanWorker();
    m_ctrl   = m_worker->controller();

    /* worker 信号 */
    connect(m_worker, &CanWorker::driverReady,   this, &MainWindow::onDriverReady);
    connect(m_worker, &CanWorker::scanDone,      this, &MainWindow::onScanDone);
    connect(m_worker, &CanWorker::channelOpened, this, &MainWindow::onChannelOpened);
    connect(m_worker, &CanWorker::frameReceived,  this, &MainWindow::onFrame);
    connect(m_worker, &CanWorker::busStats,       this, &MainWindow::onBusStats);
    connect(m_worker, &CanWorker::errorOccurred,  this, &MainWindow::onError);
    /* 协议状态机信号（worker → UI，QueuedConnection） */
    connect(m_ctrl, &UpgradeController::stateChanged,          this, &MainWindow::onStateChanged);
    connect(m_ctrl, &UpgradeController::logLine,               this, &MainWindow::onLogLine);
    connect(m_ctrl, &UpgradeController::csvRow,                 this, &MainWindow::onCsvRow);
    connect(m_ctrl, &UpgradeController::deviceList,             this, &MainWindow::onDeviceList);
    connect(m_ctrl, &UpgradeController::deviceInfo,             this, &MainWindow::onDeviceInfo);
    connect(m_ctrl, &UpgradeController::packageInfo,             this, &MainWindow::onPackageInfo);
    connect(m_ctrl, &UpgradeController::progress,               this, &MainWindow::onProgress);
    connect(m_ctrl, &UpgradeController::detailText,            this, &MainWindow::onDetailText);
    connect(m_ctrl, &UpgradeController::sessionInfo,            this, &MainWindow::onSessionInfo);
    connect(m_ctrl, &UpgradeController::handshakeCountdown,     this, &MainWindow::onHandshakeCountdown);
    connect(m_ctrl, &UpgradeController::requestRebootConfirm,   this, &MainWindow::onRequestRebootConfirm);
    connect(m_ctrl, &UpgradeController::resultCode,             this, &MainWindow::onResultCode);
    connect(m_ctrl, &UpgradeController::heartbeatInfo,          this, &MainWindow::onHeartbeatInfo);
    connect(m_ctrl, &UpgradeController::sessionSummary,          this, &MainWindow::onSessionSummary);
    /* 日志模型 */
    connect(m_log,  &LogModel::lineAdded,        this, &MainWindow::onLogLineAdded);
    /* 按钮 */
    connect(cbDevice, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDeviceChanged);
    connect(btnConnect,     &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(btnScan,        &QPushButton::clicked, this, &MainWindow::onScanClicked);
    connect(btnBrowse,      &QPushButton::clicked, this, &MainWindow::onBrowseClicked);
    connect(btnRefresh,     &QPushButton::clicked, this, &MainWindow::onRefreshClicked);
    connect(btnQueryInfo,   &QPushButton::clicked, this, &MainWindow::onQueryInfoClicked);
    connect(btnDiag,        &QPushButton::clicked, this, &MainWindow::onDiagClicked);
    connect(btnStart,       &QPushButton::clicked, this, &MainWindow::onStartClicked);
    connect(btnAbort,       &QPushButton::clicked, this, &MainWindow::onAbortClicked);
    connect(btnRehandshake, &QPushButton::clicked, this, &MainWindow::onRehandshakeClicked);
    connect(btnExportLog,   &QPushButton::clicked, this, &MainWindow::onExportClicked);
    connect(btnClearLog,    &QPushButton::clicked, this, &MainWindow::onClearLogClicked);
    connect(chkRawFrame,    &QCheckBox::toggled,   this, &MainWindow::onRawFrameToggled);
    connect(tblDevices,     &QTableWidget::itemSelectionChanged,
            this, &MainWindow::onDeviceSelected);
    /* 诊断页 */
    connect(diag, &DiagWidget::frameCaptureChanged, this, &MainWindow::onDiagCaptureChanged);
    connect(diag, &DiagWidget::resetBusRequested,   this, &MainWindow::onResetBusRequested);

    applyState(0);
    setSteps(0, false);
    m_worker->start();
    m_log->append(LogModel::Info,
                  QString("CRC 自检 %1").arg(crcSelfTest() ? "PASS" : "FAIL"));
    m_log->append(LogModel::Info, QString("加载 PCAN 驱动（PCANBasic.dll）"));
    m_worker->loadAndScan(QString("PCANBasic.dll"));
}

MainWindow::~MainWindow()
{
    if (m_worker != 0) {
        m_worker->stop();
        delete m_worker;
        m_worker = 0;
    }
    delete m_pkgUi;
    m_pkgUi = 0;
}

/* ========================================================================== */
/* 界面构造                                                                    */
/* ========================================================================== */
void MainWindow::buildUi()
{
    setWindowTitle(QString("通用 Bootloader 升级工具  v1.0"));
    resize(1100, 760);

    /* ---- 连接栏 ---- */
    cbDevice  = new QComboBox(this);            cbDevice->setObjectName("cbDevice");
    cbDevice->addItem("PCAN (PCANBasic.dll)",       (int)CanDevPcan);
    cbDevice->addItem("CANalyst-2 (ControlCAN.dll)", (int)CanDevCanalyst2);
    cbChannel = new QComboBox(this);            cbChannel->setObjectName("cbChannel");
    btnScan   = new QPushButton("扫描通道", this); btnScan->setObjectName("btnScan");
    btnConnect= new QPushButton("连接", this);   btnConnect->setObjectName("btnConnect");
    lblBaud   = new QLabel("250 Kbps · 87.5%", this); lblBaud->setObjectName("lblBaud");
    lblCanState = new QLabel("● 未连接", this);  lblCanState->setObjectName("lblCanState");

    QHBoxLayout *conn = new QHBoxLayout();
    conn->addWidget(new QLabel("设备", this));
    conn->addWidget(cbDevice);
    conn->addWidget(new QLabel("通道", this));
    conn->addWidget(cbChannel, 1);
    conn->addWidget(btnScan);
    conn->addWidget(btnConnect);
    conn->addWidget(lblBaud);
    conn->addStretch();
    conn->addWidget(lblCanState);

    /* ---- 左栏：固件包 ---- */
    edtPkgPath = new QLineEdit(this);  edtPkgPath->setObjectName("edtPkgPath");
    edtPkgPath->setReadOnly(true);
    btnBrowse  = new QPushButton("浏览…", this); btnBrowse->setObjectName("btnBrowse");
    QHBoxLayout *pkgPath = new QHBoxLayout();
    pkgPath->addWidget(edtPkgPath, 1);
    pkgPath->addWidget(btnBrowse);

    lblNodeId   = new QLabel("-", this); lblNodeId->setObjectName("lblNodeId");
    lblDevType  = new QLabel("-", this); lblDevType->setObjectName("lblDevType");
    lblVer      = new QLabel("-", this); lblVer->setObjectName("lblVer");
    lblFwSize   = new QLabel("-", this); lblFwSize->setObjectName("lblFwSize");
    lblCrc32    = new QLabel("-", this); lblCrc32->setObjectName("lblCrc32");
    lblLoadAddr = new QLabel("-", this); lblLoadAddr->setObjectName("lblLoadAddr");
    QFormLayout *form = new QFormLayout();
    form->addRow("Node_ID",   lblNodeId);
    form->addRow("DevType",   lblDevType);
    form->addRow("目标版本",  lblVer);
    form->addRow("fwSize",    lblFwSize);
    form->addRow("CRC32",     lblCrc32);
    form->addRow("loadAddr",  lblLoadAddr);
    grpPkgInfo = new QGroupBox("固件包（一机一包）", this);
    grpPkgInfo->setObjectName("grpPkgInfo");
    QVBoxLayout *pkgBox = new QVBoxLayout(grpPkgInfo);
    pkgBox->addLayout(pkgPath);
    pkgBox->addLayout(form);
    lblPkgCheck = new QLabel("未加载固件包", this);
    lblPkgCheck->setObjectName("lblPkgCheck");
    lblPkgCheck->setWordWrap(true);
    pkgBox->addWidget(lblPkgCheck);

    /* ---- 左栏：在线设备 ---- */
    tblDevices = new QTableWidget(0, 5, this);
    tblDevices->setObjectName("tblDevices");
    QStringList dh;
    dh << "ID" << "DevType" << "HW" << "Ver" << "SN";
    tblDevices->setHorizontalHeaderLabels(dh);
    tblDevices->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tblDevices->setSelectionBehavior(QAbstractItemView::SelectRows);
    tblDevices->setSelectionMode(QAbstractItemView::SingleSelection);
    tblDevices->verticalHeader()->setVisible(false);
    tblDevices->horizontalHeader()->setStretchLastSection(true);
    btnRefresh = new QPushButton("刷新设备", this);
    btnRefresh->setObjectName("btnRefresh");
    btnQueryInfo = new QPushButton("查询 APP 版本", this);
    btnQueryInfo->setObjectName("btnQueryInfo");
    btnQueryInfo->setToolTip(QString("向选中设备发 0x03，验证 PC2DEV(node) 单播通路；"
                                     "不涉及擦除，可在升级前反复点击"));
    btnDiag = new QPushButton("设备诊断", this);
    btnDiag->setObjectName("btnDiag");
    btnDiag->setToolTip(QString("向广播 0x09F 发 0x0E，读取设备固件构建标签与 "
                                "CAN 过滤器 bank0 实际内容；不依赖单播通路，"
                                "用于确认新固件是否已烧入及单播 ID 是否放行"));
    QHBoxLayout *devBtns = new QHBoxLayout();
    devBtns->addWidget(btnRefresh);
    devBtns->addWidget(btnQueryInfo);
    devBtns->addWidget(btnDiag);
    QGroupBox *grpDev = new QGroupBox("在线设备（0x02 枚举）", this);
    QVBoxLayout *devBox = new QVBoxLayout(grpDev);
    devBox->addWidget(tblDevices, 1);
    devBox->addLayout(devBtns);

    QVBoxLayout *left = new QVBoxLayout();
    left->addWidget(grpPkgInfo);
    left->addWidget(grpDev, 1);

    /* ---- 右栏：流程 ---- */
    QWidget *widgetSteps = new QWidget(this);
    widgetSteps->setObjectName("widgetSteps");
    QHBoxLayout *steps = new QHBoxLayout(widgetSteps);
    const char *names[] = { "① 连接", "② 上线", "③ 信息", "④ 传输", "⑤ 确认" };
    int i;
    for (i = 0; i < 5; i++) {
        QLabel *l = new QLabel(QString(names[i]), widgetSteps);
        l->setAlignment(Qt::AlignCenter);
        l->setMinimumHeight(26);
        steps->addWidget(l, 1);
        m_steps.append(l);
    }

    lblHint = new QLabel("请先连接 CAN 通道", this);
    lblHint->setObjectName("lblHint");
    lblHint->setWordWrap(true);
    lblHint->setMinimumHeight(30);

    progressBar = new QProgressBar(this);
    progressBar->setObjectName("progressBar");
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->setFormat("%p%  (%v / %m 块)");

    lblMetricBlocks = new QLabel("0 / 0", this);
    lblMetricRate   = new QLabel("0.0 KB/s", this);
    lblMetricRetry  = new QLabel("0", this);
    lblMetricEta    = new QLabel("-", this);
    QHBoxLayout *metrics = new QHBoxLayout();
    const char *mnames[] = { "已传块", "速率", "重传", "剩余" };
    QLabel *ml[4] = { lblMetricBlocks, lblMetricRate, lblMetricRetry, lblMetricEta };
    for (i = 0; i < 4; i++) {
        QGroupBox *g = new QGroupBox(QString(mnames[i]), this);
        QVBoxLayout *gv = new QVBoxLayout(g);
        ml[i]->setAlignment(Qt::AlignCenter);
        gv->addWidget(ml[i]);
        metrics->addWidget(g, 1);
    }

    lblDetail = new QLabel("Offset -  Seq -  BlockCrc16 -  Token -", this);
    lblDetail->setObjectName("lblDetail");
    lblToken  = new QLabel("会话 Token -  /  nodeId -  /  通道 -", this);

    txtLog = new QPlainTextEdit(this);
    txtLog->setObjectName("txtLog");
    txtLog->setReadOnly(true);
    txtLog->setMaximumBlockCount(5000);
    QFont mono("Consolas", 9);
    txtLog->setFont(mono);

    btnStart       = new QPushButton("开始升级", this); btnStart->setObjectName("btnStart");
    btnAbort       = new QPushButton("中止升级", this); btnAbort->setObjectName("btnAbort");
    btnRehandshake = new QPushButton("重新握手", this);
    btnRehandshake->setObjectName("btnRehandshake");
    chkRawFrame    = new QCheckBox("原始帧", this); chkRawFrame->setObjectName("chkRawFrame");
    btnExportLog   = new QPushButton("导出日志", this);
    btnExportLog->setObjectName("btnExportLog");
    btnClearLog    = new QPushButton("清空日志", this);
    btnClearLog->setObjectName("btnClearLog");
    btnClearLog->setToolTip(QString("清空日志显示区与内存中的文本/CSV 结构化日志；"
                                    "升级进行中禁用，避免会话日志不完整"));
    QHBoxLayout *buttons = new QHBoxLayout();
    buttons->addWidget(btnStart);
    buttons->addWidget(btnAbort);
    buttons->addWidget(btnRehandshake);
    buttons->addStretch();
    buttons->addWidget(chkRawFrame);
    buttons->addWidget(btnExportLog);
    buttons->addWidget(btnClearLog);

    QVBoxLayout *right = new QVBoxLayout();
    right->addWidget(widgetSteps);
    right->addWidget(lblHint);
    right->addWidget(progressBar);
    right->addLayout(metrics);
    right->addWidget(lblDetail);
    right->addWidget(lblToken);
    right->addWidget(new QLabel("日志（分级，默认块级，100 ms 聚合）", this));
    right->addWidget(txtLog, 1);
    right->addLayout(buttons);

    QHBoxLayout *mid = new QHBoxLayout();
    mid->addLayout(left, 1);
    mid->addLayout(right, 135);

    QWidget *mainPage = new QWidget(this);
    QVBoxLayout *root = new QVBoxLayout(mainPage);
    root->addLayout(conn);
    root->addLayout(mid, 1);

    tabs = new QTabWidget(this);
    tabs->setObjectName("tabs");
    diag = new DiagWidget(this);
    tabs->addTab(mainPage, "主界面");
    tabs->addTab(diag, "诊断 / 总线监视");

    setCentralWidget(tabs);
    statusBar()->showMessage("Qt 5.13.2 / MinGW 7.3 64-bit · 250 Kbps · 48 B 块");
}

/* ========================================================================== */
/* 通用工具                                                                    */
/* ========================================================================== */
void MainWindow::post(int type, quint32 u32, const QString &text)
{
    CanWorker::Command c;
    c.type = static_cast<CanWorker::CommandType>(type);
    c.u32  = u32;
    c.text = text;
    m_worker->postCommand(c);
}

QString MainWindow::kvValue(const QString &kv, const QString &key)
{
    QStringList parts = kv.split(';');
    int i;
    for (i = 0; i < parts.size(); i++) {
        int p = parts.at(i).indexOf('=');
        if ((p > 0) && (parts.at(i).left(p) == key)) {
            return parts.at(i).mid(p + 1);
        }
    }
    return QString();
}

void MainWindow::logLocal(int level, const QString &text)
{
    m_log->append(static_cast<LogModel::Level>(level), text);
}

void MainWindow::setHint(const QString &text, int level)
{
    lblHint->setText(text);
    switch (level) {
    case 1:  lblHint->setStyleSheet("color:#c26a00; font-weight:bold;"); break;
    case 2:  lblHint->setStyleSheet("color:#c02020; font-weight:bold;"); break;
    case 3:  lblHint->setStyleSheet("color:#1a7f37; font-weight:bold;"); break;
    default: lblHint->setStyleSheet("color:#2050a0;"); break;
    }
}

void MainWindow::setSteps(int active, bool error)
{
    int i;
    for (i = 0; i < m_steps.size(); i++) {
        QLabel *l = m_steps.at(i);
        QString s = l->text();
        /* 去掉前缀后重新加 */
        s.remove(0, 2);
        if (i < active) {
            l->setText("✓ " + s);
            l->setStyleSheet("color:#1a7f37; font-weight:bold;");
        } else if (i == active) {
            l->setText((error ? "✗ " : "● ") + s);
            l->setStyleSheet(error ? "color:#c02020; font-weight:bold;" :
                                    "color:#2050a0; font-weight:bold;");
        } else {
            l->setText("○ " + s);
            l->setStyleSheet("color:#888;");
        }
    }
}

void MainWindow::refreshButtons()
{
    int s = m_state;
    bool busy = (s == 3) || (s == 4);
    btnConnect->setText(m_connected ? "断开" : "连接");
    btnConnect->setEnabled(!busy);
    cbChannel->setEnabled(!m_connected);
    cbDevice->setEnabled(!m_connected && !busy);
    btnScan->setEnabled(!m_connected);
    btnBrowse->setEnabled(!busy);
    btnRefresh->setEnabled((s == 2) || (s == 6) || (s == 0));
    btnQueryInfo->setEnabled((s == 2) && (m_nodeId != 0U));
    btnDiag->setEnabled(m_connected);
    btnStart->setEnabled((s == 2) && m_pkgCheckOk);
    btnAbort->setEnabled(busy);
    btnRehandshake->setEnabled(s == 6);
    chkRawFrame->setEnabled(true);
    btnExportLog->setEnabled(true);
    /* 升级中禁用：clear() 会同时清掉 CSV 结构化日志，导致会话落盘不完整 */
    btnClearLog->setEnabled(!busy);
}

void MainWindow::applyState(int state)
{
    m_state = state;
    switch (state) {
    case 0: setSteps(0, false); break;
    case 1: setSteps(1, false); break;
    case 2: setSteps(2, false); break;
    case 3: setSteps(3, false); break;
    case 4: setSteps(4, false); break;
    case 5: setSteps(4, false); break;
    default: setSteps(3, true); break;   /* SE：当前步骤标红 */
    }
    refreshButtons();
    diag->setSessionInfo(m_token, m_nodeId, m_channelLabel, state);
}

void MainWindow::updatePackageCheck()
{
    QStringList errs;
    bool found = false;
    m_rollbackWarn = false;
    int i;
    if (!m_pkgInfoUi.valid) {
        errs << QString("未加载合法固件包");
    } else if (m_selectedNodeId == 0) {
        errs << QString("未选择目标设备");
    } else {
        DeviceRow row;
        for (i = 0; i < m_devices.size(); i++) {
            if (m_devices.at(i).nodeId == m_selectedNodeId) {
                row = m_devices.at(i);
                found = true;
                break;
            }
        }
        if (!found) {
            errs << QString("所选设备不在枚举列表中，请刷新设备");
        } else {
            /* 救砖模式：设备回落默认 Node_ID 时忽略一机一包 nodeId 校验，
               与 UpgradeController::startUpgrade() 的放行条件同源，保证
               「任意已选包都能下发」（现场需只保留一台设备在线）。 */
            if ((m_pkgInfoUi.nodeId != (quint8)m_selectedNodeId) &&
                (m_selectedNodeId != (int)BL_NODE_ID_DEFAULT)) {
                errs << QString("包内 nodeId=%1，所选设备 nodeId=%2，请更换固件包")
                        .arg((int)m_pkgInfoUi.nodeId).arg(m_selectedNodeId);
            }
            /* DevType=0 = 未知/未编程（空片无有效 APP）或通配包：
               任一侧为 0 表示无型号信息可比，跳过型号比对（与 startUpgrade 同源）。 */
            if ((row.devType != 0U) && (m_pkgInfoUi.devType != 0U) &&
                (row.devType != m_pkgInfoUi.devType)) {
                errs << QString("包内 DevType=0x%1，设备 DevType=0x%2，请更换固件包")
                        .arg(m_pkgInfoUi.devType, 4, 16, QChar('0'))
                        .arg(row.devType, 4, 16, QChar('0'));
            }
            quint32 maxSize = (m_pkgInfoUi.loadAddr == BL_APP_START_F407) ?
                              BL_APP_MAX_F407 : BL_APP_MAX_F103;
            if (m_pkgInfoUi.fwSize > maxSize) {
                errs << QString("fwSize=%1 超过该平台 APP 区容量 %2")
                        .arg(m_pkgInfoUi.fwSize).arg(maxSize);
            }
            if ((m_pkgInfoUi.loadAddr != BL_APP_START_F407) &&
                (m_pkgInfoUi.loadAddr != BL_APP_START_F103)) {
                errs << QString("loadAddr 不是 F407/F103 的 APP 起始地址");
            }
            if (m_curVerKnown) {
                /* v1.5 起固件放开防回滚，允许降版升级；只比 major.minor 两位，
                   命中时置位 m_rollbackWarn 做文字提示，不再加入 errs 拦截。 */
                quint32 target = ((quint32)m_pkgInfoUi.verMajor << 8U) |
                                 (quint32)m_pkgInfoUi.verMinor;
                quint32 cur = ((quint32)m_curMaj << 8U) | (quint32)m_curMin;
                if (target < cur) {
                    m_rollbackWarn = true;
                }
            }
        }
    }
    m_pkgCheckOk = errs.isEmpty();
    if (m_pkgCheckOk) {
        bool rescue = ((m_selectedNodeId == (int)BL_NODE_ID_DEFAULT) &&
                       (m_pkgInfoUi.nodeId != (quint8)m_selectedNodeId));
        QString txt;
        if (m_rollbackWarn) {
            txt = QString("【版本回滚】当前 APP %1.%2 → 目标 %3.%4；允许降版升级，"
                          "完成后 APP_INFO 将记录为低版本")
                      .arg(m_curMaj).arg(m_curMin)
                      .arg((int)m_pkgInfoUi.verMajor).arg((int)m_pkgInfoUi.verMinor);
            if (rescue) {
                txt += QString("；救砖模式：已忽略包内 nodeId 校验（仅保留一台在线）");
            }
        } else if (rescue) {
            txt = QString("✓ 救砖模式：已忽略包内 nodeId 校验，可开始升级（仅保留一台在线）");
        } else {
            txt = QString("✓ 包与设备匹配，可开始升级");
        }
        lblPkgCheck->setText(txt);
        lblPkgCheck->setStyleSheet(m_rollbackWarn
                                   ? "color:#b26a00; font-weight:bold;"
                                   : "color:#1a7f37; font-weight:bold;");
    } else {
        lblPkgCheck->setText(errs.join("；"));
        lblPkgCheck->setStyleSheet("color:#c02020;");
    }
    refreshButtons();
}

void MainWindow::autoSaveLog(const QString &summary)
{
    QString dir = QDir::currentPath() + "/log";
    QDir().mkpath(dir);
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHMMss");
    QString base  = dir + "/upgrade_" + stamp;
    bool ok1 = m_log->exportCsv(base + ".csv", summary);
    bool ok2 = m_log->exportText(base + ".txt", summary);
    logLocal(0, QString("会话日志已落盘：%1.csv / .txt（%2 / %3）")
                    .arg(base).arg(ok1 ? "CSV OK" : "CSV FAIL")
                    .arg(ok2 ? "TXT OK" : "TXT FAIL"));
}

/* ========================================================================== */
/* worker / 协议信号                                                          */
/* ========================================================================== */
void MainWindow::onDriverReady(bool ok, const QString &msg)
{
    m_log->append(ok ? LogModel::Info : LogModel::Error, msg);
    if (!ok) {
        lblCanState->setText("● 驱动加载失败");
    }
}

void MainWindow::onScanDone(const QStringList &labels, const QList<int> &handles,
                            const QList<bool> &available)
{
    int i;
    cbChannel->clear();
    m_handles.clear();
    for (i = 0; i < labels.size(); i++) {
        if (available.at(i)) {
            cbChannel->addItem(labels.at(i), handles.at(i));
            m_handles.append(handles.at(i));
        }
    }
    logLocal(0, QString("通道扫描完成，可用 %1 / %2 路")
                    .arg(cbChannel->count()).arg(labels.size()));
    refreshButtons();
}

void MainWindow::onChannelOpened(bool ok, const QString &msg)
{
    m_connected = ok;
    m_log->append(ok ? LogModel::Info : LogModel::Error, msg);
    QString dev = (cbDevice->currentData().toInt() == (int)CanDevCanalyst2)
                ? QString("CANalyst-2") : QString("PCAN");
    lblCanState->setText(ok ? ("● " + dev + " 已连接") : "● 连接失败");
    lblCanState->setStyleSheet(ok ? "color:#1a7f37;" : "color:#c02020;");
    cbChannel->setEnabled(!ok);
    if (ok) {
        post(CanWorker::CmdBeginHandshake, 0U, cbChannel->currentText());
    } else {
        applyState(0);
    }
    refreshButtons();
}

void MainWindow::onFrame(quint32 id, quint8 dlc, const QByteArray &data, quint64 tsUs)
{
    diag->onFrame(id, dlc, data, tsUs);
}

void MainWindow::onBusStats(quint32 rx, quint32 tx, quint32 errors)
{
    diag->setBusStats(rx, tx, errors);
}

void MainWindow::onError(const QString &msg)
{
    m_log->append(LogModel::Error, msg);
    statusBar()->showMessage(msg, 5000);
}

void MainWindow::onStateChanged(int state, const QString &hint)
{
    applyState(state);
    /* 重新握手会 resetSession() 把控制器的 m_nodeId 清 0，而 UI 侧
       m_selectedNodeId 仍保留；onDeviceList() 用 QSignalBlocker 重建表格并
       selectRow() 恢复高亮，itemSelectionChanged 不会触发，于是出现
       「UI 显示包与设备匹配、控制器却认为未选中设备」的死锁。
       进入就绪态时若两侧不一致，补发一次 CmdSelectNode 重新绑定。 */
    if ((state == 2) && (m_selectedNodeId != 0) &&
        (m_nodeId != (quint8)m_selectedNodeId)) {
        bool inList = false;
        int i;
        for (i = 0; i < m_devices.size(); i++) {
            if ((int)m_devices.at(i).nodeId == m_selectedNodeId) {
                inList = true;
                break;
            }
        }
        if (inList) {
            logLocal(1, QString("检测到重新握手后 nodeId 未同步，自动重选 nodeId=%1")
                            .arg(m_selectedNodeId));
            post(CanWorker::CmdSelectNode, (quint32)m_selectedNodeId);
        }
    }
    int level = 0;
    if (state == 1) { level = 1; }
    else if (state == 6) { level = 2; }
    else if (state == 5) { level = 3; }
    if (state == 1) {
        setHint(QString("请手动复位 / 重新上电目标设备　剩余 %1 s").arg(m_countdown), 1);
    } else if (!hint.isEmpty()) {
        setHint(hint, level);
    }
    statusBar()->showMessage(QString("状态 S%1").arg(state), 3000);
}

void MainWindow::onLogLine(int level, const QString &text)
{
    m_log->append(static_cast<LogModel::Level>(level), text);
}

void MainWindow::onLogLineAdded(const QString &line)
{
    txtLog->appendPlainText(line);
}

void MainWindow::onCsvRow(const QString &row)
{
    m_log->appendCsv(row);
}

void MainWindow::onDeviceList(const QList<DeviceRow> &devices)
{
    int i;
    m_devices = devices;
    {
        QSignalBlocker blocker(tblDevices);
        tblDevices->setRowCount(0);
        for (i = 0; i < devices.size(); i++) {
            const DeviceRow &r = devices.at(i);
            int row = tblDevices->rowCount();
            tblDevices->insertRow(row);
            tblDevices->setItem(row, 0, new QTableWidgetItem(QString::number((int)r.nodeId)));
            QTableWidgetItem *itDev = new QTableWidgetItem(
                QString("0x%1").arg(r.devType, 4, 16, QChar('0')));
            if (r.devType == 0U) {
                itDev->setToolTip(QString("设备无有效 APP_INFO，型号未知（空片首次烧录）；"
                                          "任选合法型号固件包即可，升级后写入包内 DevType"));
            }
            tblDevices->setItem(row, 1, itDev);
            tblDevices->setItem(row, 2, new QTableWidgetItem(QString::number((int)r.hwVer)));
            tblDevices->setItem(row, 3, new QTableWidgetItem(
                QString("%1.%2").arg((int)r.verMajor).arg((int)r.verMinor)));
            tblDevices->setItem(row, 4, new QTableWidgetItem(
                QString("0x%1").arg(r.snL, 4, 16, QChar('0'))));
            if ((int)r.nodeId == m_selectedNodeId) {
                tblDevices->selectRow(row);
            }
        }
    }
    updatePackageCheck();
}

void MainWindow::onDeviceInfo(quint8 nodeId, quint16 devType, quint8 hwVer,
                              int maj, int min, quint32 size, quint32 crc)
{
    if ((nodeId == 0U) || (size == 0U && crc == 0U && maj == 0 && min == 0)) {
        logLocal(0, "当前设备无有效 APP_INFO（0x83 全 0）");
        m_curVerKnown = false;
        updatePackageCheck();
        return;
    }
    m_curVerKnown = true;
    m_curMaj = maj; m_curMin = min;
    logLocal(0, QString("当前 APP 版本 %1.%2，DevType=0x%3，Size=%4，CRC32=0x%5")
                    .arg(maj).arg(min)
                    .arg(devType, 4, 16, QChar('0')).arg(size)
                    .arg(crc, 8, 16, QChar('0')));
    (void)hwVer;
    updatePackageCheck();
}

void MainWindow::onPackageInfo(const QString &kv)
{
    lblNodeId->setText(kvValue(kv, "nodeId"));
    lblDevType->setText(kvValue(kv, "devType"));
    lblVer->setText(kvValue(kv, "ver"));
    lblFwSize->setText(kvValue(kv, "fwSize") + " B / " +
                       QString::number(BL_BLOCK_COUNT(kvValue(kv, "fwSize").toUInt())) + " 块");
    lblCrc32->setText(kvValue(kv, "crc32"));
    lblLoadAddr->setText(kvValue(kv, "loadAddr"));
    edtPkgPath->setText(kvValue(kv, "path"));
    progressBar->setRange(0, BL_BLOCK_COUNT(kvValue(kv, "fwSize").toUInt()));
    updatePackageCheck();
}

void MainWindow::onProgress(int done, int total, double rate, int retries, int eta)
{
    if (total > 0) {
        progressBar->setRange(0, total);
        progressBar->setValue(done);
    }
    lblMetricBlocks->setText(QString("%1 / %2").arg(done).arg(total));
    lblMetricRate->setText(QString::number(rate, 'f', 1) + " KB/s");
    lblMetricRetry->setText(QString::number(retries));
    lblMetricEta->setText(eta > 0 ? QString("%1 s").arg(eta) : "-");
}

void MainWindow::onDetailText(const QString &text)
{
    lblDetail->setText(text);
}

void MainWindow::onSessionInfo(quint32 token, quint8 nodeId, const QString &channel)
{
    m_token = token;
    m_nodeId = nodeId;
    if (!channel.isEmpty()) {
        m_channelLabel = channel;
    }
    lblToken->setText(QString("会话 Token 0x%1  /  nodeId %2  /  通道 %3")
                          .arg(token, 8, 16, QChar('0'))
                          .arg((int)nodeId)
                          .arg(m_channelLabel.isEmpty() ? QString("-") : m_channelLabel));
    diag->setSessionInfo(token, nodeId, m_channelLabel, m_state);
    /* 「查询 APP 版本」按钮依赖 m_nodeId，会话选中态变化时刷新使能 */
    refreshButtons();
}

void MainWindow::onHandshakeCountdown(int remainSec)
{
    m_countdown = remainSec;
    if (m_state == 1) {
        setHint(QString("请手动复位 / 重新上电目标设备　剩余 %1 s").arg(remainSec), 1);
    }
}

void MainWindow::onRequestRebootConfirm(quint32 recvSize)
{
    QMessageBox::StandardButton r = QMessageBox::question(this,
        QString("确认重启设备"),
        QString("固件校验通过（设备实收 %1 字节；末块不足 48 B 按 0xFF 补齐，属正常）。"
                "确认重启设备？\n\n"
                "重启后设备将把暂存区固件搬运到 APP 区并跳转新 APP，期间请勿断电。")
            .arg(recvSize),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (r == QMessageBox::Yes) {
        post(CanWorker::CmdConfirmReboot);
        logLocal(0, "已确认重启，发送 0x09");
    } else {
        logLocal(1, "已取消重启，设备仍在等待确认，可继续等待或中止升级");
    }
}

void MainWindow::onResultCode(quint8 code, const QString &text)
{
    logLocal((code == BL_RES_OK) ? 0 : 2,
             QString("0x88 结果码 0x%1：%2").arg(code, 2, 16, QChar('0')).arg(text));
    if (code != BL_RES_OK) {
        setHint(text, 2);
    }
}

void MainWindow::onHeartbeatInfo(int activeCh, bool consistent)
{
    (void)consistent;   /* 一致性由诊断页按「期望 CAN 通道」本地判定 */
    m_hbCount++;
    diag->setHeartbeat(activeCh, m_hbCount);
}

void MainWindow::onSessionSummary(const QString &text)
{
    m_lastSummary = text;
    logLocal(0, QString("会话结束：%1").arg(text));
    autoSaveLog(text);
}

/* ========================================================================== */
/* 用户动作                                                                    */
/* ========================================================================== */
void MainWindow::onDeviceChanged(int index)
{
    Q_UNUSED(index);
    int dev = cbDevice->currentData().toInt();
    bool canalyst = (dev == (int)CanDevCanalyst2);
    QString name = canalyst ? QString("CANalyst-2") : QString("PCAN");
    QString dll  = canalyst ? QString("ControlCAN.dll") : QString("PCANBasic.dll");

    if (m_connected) {
        post(CanWorker::CmdClose);
        m_connected = false;
        lblCanState->setText("● 未连接");
        lblCanState->setStyleSheet("");
        cbChannel->setEnabled(true);
        applyState(0);
    }
    cbChannel->clear();
    m_handles.clear();
    m_log->append(LogModel::Info, QString("切换设备：%1，加载 %2").arg(name).arg(dll));
    /* 队列顺序：先换驱动实例，再加载新 dll，最后扫描通道 */
    post(CanWorker::CmdSelectDevice, (quint32)dev);
    m_worker->loadAndScan(dll);
    refreshButtons();
}

void MainWindow::onConnectClicked()
{
    if (m_connected) {
        post(CanWorker::CmdClose);
        m_connected = false;
        lblCanState->setText("● 未连接");
        lblCanState->setStyleSheet("");
        cbChannel->setEnabled(true);
        applyState(0);
        return;
    }
    if (cbChannel->currentIndex() < 0) {
        return;
    }
    post(CanWorker::CmdOpen, (quint32)cbChannel->currentData().toInt(),
         cbChannel->currentText());
}

void MainWindow::onScanClicked()
{
    post(CanWorker::CmdScan);
}

void MainWindow::onBrowseClicked()
{
    QString path = QFileDialog::getOpenFileName(this, "选择 mergeBin 合并包", QString(),
                                                "固件包 (*.bin);;所有文件 (*.*)");
    if (path.isEmpty()) {
        return;
    }
    if (!m_pkgUi->load(path, &m_pkgInfoUi)) {
        logLocal(2, QString("固件包加载失败：%1").arg(m_pkgInfoUi.error));
        lblPkgCheck->setText(m_pkgInfoUi.error);
        lblPkgCheck->setStyleSheet("color:#c02020;");
        m_pkgCheckOk = false;
        refreshButtons();
        return;
    }
    logLocal(0, QString("已选择固件包：%1（%2 字节 / %3 块）")
                    .arg(path).arg(m_pkgInfoUi.fwSize)
                    .arg(BL_BLOCK_COUNT(m_pkgInfoUi.fwSize)));
    post(CanWorker::CmdSetPackage, 0U, path);   /* worker 侧独立解析用于分块 */
    updatePackageCheck();
}

void MainWindow::onRefreshClicked()
{
    post(CanWorker::CmdRefreshEnum);
}

void MainWindow::onQueryInfoClicked()
{
    post(CanWorker::CmdQueryInfo);
}

void MainWindow::onDiagClicked()
{
    post(CanWorker::CmdDiag);
}

void MainWindow::onStartClicked()
{
    if (!m_pkgCheckOk) {
        logLocal(2, "开始升级被拒绝：一机一包校验未通过");
        return;
    }
    /* 兜底：UI 选中与控制器会话内 nodeId 不同步时，先补一次选中命令。
       命令按投递顺序在同一 worker tick 内执行，随后 CmdStartUpgrade 即可正常开始。 */
    if ((m_selectedNodeId != 0) && (m_nodeId != (quint8)m_selectedNodeId)) {
        logLocal(1, QString("检测到会话内 nodeId 未同步，自动重选 nodeId=%1 后开始升级")
                        .arg(m_selectedNodeId));
        post(CanWorker::CmdSelectNode, (quint32)m_selectedNodeId);
    }
    if (m_rollbackWarn) {
        logLocal(1, QString("【版本回滚】当前 APP %1.%2 → 目标 %3.%4，本次为降版升级（固件允许）")
                        .arg(m_curMaj).arg(m_curMin)
                        .arg((int)m_pkgInfoUi.verMajor).arg((int)m_pkgInfoUi.verMinor));
    }
    post(CanWorker::CmdStartUpgrade);
}

void MainWindow::onAbortClicked()
{
    post(CanWorker::CmdAbort);
}

void MainWindow::onRehandshakeClicked()
{
    post(CanWorker::CmdRehandshake);
}

void MainWindow::onExportClicked()
{
    QString base = QFileDialog::getSaveFileName(this, "导出日志",
        QDir::currentPath() + "/log/upgrade_" +
        QDateTime::currentDateTime().toString("yyyyMMdd_HHMMss"), "CSV (*.csv)");
    if (base.isEmpty()) {
        return;
    }
    if (!base.endsWith(".csv", Qt::CaseInsensitive)) {
        base += ".csv";
    }
    QString txt = base.left(base.size() - 4) + ".txt";
    bool a = m_log->exportCsv(base, m_lastSummary);
    bool b = m_log->exportText(txt, m_lastSummary);
    logLocal((a && b) ? 0 : 2, QString("导出日志：CSV %1 / TXT %2")
                                 .arg(a ? "OK" : "FAIL").arg(b ? "OK" : "FAIL"));
}

void MainWindow::onClearLogClicked()
{
    txtLog->clear();
    m_log->clear();          /* 同时清文本行与 CSV 结构化行 */
    logLocal(0, "日志已清空（显示区 + 文本/CSV 结构化日志）");
}

void MainWindow::onRawFrameToggled(bool on)
{
    post(CanWorker::CmdRawFrame, on ? 1U : 0U);
    diag->setFrameCapture(on);
}

void MainWindow::onDiagCaptureChanged(bool on)
{
    if (chkRawFrame->isChecked() != on) {
        QSignalBlocker blocker(chkRawFrame);
        chkRawFrame->setChecked(on);
    }
    post(CanWorker::CmdRawFrame, on ? 1U : 0U);
}

void MainWindow::onResetBusRequested()
{
    QMessageBox::StandardButton r = QMessageBox::question(this, "重置总线",
        QString("确认执行 CAN_Reset 重置总线？升级过程中重置会导致当前会话失败。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (r == QMessageBox::Yes) {
        post(CanWorker::CmdReset);
        logLocal(1, "已请求重置总线");
    }
}

void MainWindow::onDeviceSelected()
{
    int row = tblDevices->currentRow();
    if ((row < 0) || (tblDevices->item(row, 0) == 0)) {
        return;
    }
    int n = tblDevices->item(row, 0)->text().toInt();
    if ((n < (int)BL_NODE_ID_MIN) || (n > (int)BL_NODE_ID_MAX)) {
        return;
    }
    /* 仅在「UI 与控制器已同步」时才允许早退：重新握手后控制器 m_nodeId
       被清零，此时点击已高亮的同一行必须补发 CmdSelectNode，否则会一直
       卡在「无法开始：请先选择固件包与在线设备」。 */
    if ((n == m_selectedNodeId) && (m_nodeId == (quint8)n)) {
        return;
    }
    if (n != m_selectedNodeId) {
        m_selectedNodeId = n;
        m_curVerKnown = false;
    }
    logLocal(0, QString("已选中设备 nodeId=%1").arg(n));
    post(CanWorker::CmdSelectNode, (quint32)n);
    updatePackageCheck();
}
