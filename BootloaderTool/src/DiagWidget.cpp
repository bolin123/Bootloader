/**
 * @file    DiagWidget.cpp
 * @brief   诊断页：原始帧环形表、总线状态、U-07 通道一致性告警、会话信息
 */
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QComboBox>
#include <QPushButton>
#include <QString>
#include "DiagWidget.h"
#include "ProtoDefs.h"

QString DiagWidget::cmdName(quint8 cmd)
{
    switch (cmd) {
    case BL_CMD_TERMINATE:     return "0x01 终止启动";
    case BL_CMD_ENUM:          return "0x02 枚举";
    case BL_CMD_INFO_QUERY:    return "0x03 信息查询";
    case BL_CMD_NOTIFY:        return "0x04 升级通知";
    case BL_CMD_INFO_REPLY:    return "0x05 信息应答";
    case BL_CMD_DATA:          return "0x07 数据";
    case BL_CMD_REBOOT:        return "0x09 重启";
    case BL_CMD_ABORT:         return "0x0A 中止";
    case BL_CMD_HEARTBEAT:     return "0x0B 心跳";
    case BL_CMD_ENUM_REPLY:    return "0x82 枚举应答";
    case BL_CMD_INFO_REPORT:   return "0x83 信息上报";
    case BL_CMD_READY:         return "0x84 就绪";
    case BL_CMD_INFO_REQUEST:  return "0x85 信息请求";
    case BL_CMD_DATA_REQUEST:  return "0x86 数据请求";
    case BL_CMD_BLOCK_ACK:     return "0x87 块确认";
    case BL_CMD_RESULT:        return "0x88 结果";
    case BL_CMD_HEARTBEAT_ACK: return "0x8B 心跳应答";
    default:                   return QString("0x%1").arg((int)cmd, 2, 16, QChar('0'));
    }
}

DiagWidget::DiagWidget(QWidget *parent)
    : QWidget(parent), m_table(0), m_bus(0), m_chWarn(0), m_session(0),
      m_cbExpect(0), m_btnClear(0), m_btnReset(0), m_btnCapture(0),
      m_total(0U), m_capture(false), m_activeCh(0), m_heartbeats(0),
      m_rx(0U), m_tx(0U), m_err(0U)
{
    m_table = new QTableWidget(0, 6, this);
    QStringList hdr;
    hdr << "时间戳(us)" << "方向" << "CAN ID" << "DLC" << "数据(HEX)" << "指令";
    m_table->setHorizontalHeaderLabels(hdr);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 110);
    m_table->setColumnWidth(1, 60);
    m_table->setColumnWidth(2, 90);
    m_table->setColumnWidth(3, 45);
    m_table->setColumnWidth(4, 220);

    m_bus     = new QLabel("RX 0 / TX 0 / 错误 0", this);
    m_chWarn  = new QLabel("设备活动 CAN 通道：未知", this);
    m_session = new QLabel("Token - / nodeId - / 通道 - / 状态 S0", this);
    m_cbExpect = new QComboBox(this);
    m_cbExpect->addItem("期望 CAN1", 1);
    m_cbExpect->addItem("期望 CAN2", 2);
    m_btnCapture = new QPushButton("开始采集原始帧", this);
    m_btnCapture->setCheckable(true);
    m_btnCapture->setChecked(false);
    m_btnClear  = new QPushButton("清空", this);
    m_btnReset  = new QPushButton("重置总线", this);

    QHBoxLayout *h1 = new QHBoxLayout();
    h1->addWidget(m_bus);
    h1->addStretch();
    h1->addWidget(new QLabel("期望设备 CAN 通道", this));
    h1->addWidget(m_cbExpect);
    h1->addWidget(m_btnCapture);
    h1->addWidget(m_btnClear);
    h1->addWidget(m_btnReset);

    QVBoxLayout *v = new QVBoxLayout(this);
    v->addLayout(h1);
    v->addWidget(m_chWarn);
    v->addWidget(m_session);
    v->addWidget(m_table, 1);
    setLayout(v);

    connect(m_btnCapture, &QPushButton::clicked, this, &DiagWidget::onCaptureToggled);
    connect(m_btnClear,   &QPushButton::clicked, this, &DiagWidget::onClearClicked);
    connect(m_btnReset,   &QPushButton::clicked, this, &DiagWidget::onResetClicked);
    connect(m_cbExpect,   static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, &DiagWidget::checkConsistency);
}

bool DiagWidget::frameCapture() const { return m_capture; }

void DiagWidget::setFrameCapture(bool on)
{
    m_capture = on;
    m_btnCapture->setChecked(on);
    m_btnCapture->setText(on ? "停止采集原始帧" : "开始采集原始帧");
}

void DiagWidget::onCaptureToggled(bool on)
{
    setFrameCapture(on);
    emit frameCaptureChanged(on);
}

void DiagWidget::onClearClicked()
{
    resetCount();
}

void DiagWidget::onResetClicked()
{
    emit resetBusRequested();
}

void DiagWidget::resetCount()
{
    m_total = 0U;
    m_table->setRowCount(0);
}

void DiagWidget::setBusStats(quint32 rx, quint32 tx, quint32 errors)
{
    m_rx  = rx;
    m_tx  = tx;
    m_err = errors;
    m_bus->setText(QString("RX %1 / TX %2 / 错误 %3")
                      .arg(rx).arg(tx).arg(errors));
}

void DiagWidget::setHeartbeat(int activeCh, int heartbeats)
{
    m_activeCh   = activeCh;
    m_heartbeats = heartbeats;
    checkConsistency();
}

void DiagWidget::setSessionInfo(quint32 token, quint8 nodeId,
                                const QString &channel, int state)
{
    m_session->setText(QString("Token 0x%1 / nodeId %2 / 通道 %3 / 状态 S%4 / 心跳 %5 次")
                          .arg(token, 8, 16, QChar('0'))
                          .arg((int)nodeId)
                          .arg(channel.isEmpty() ? QString("-") : channel)
                          .arg(state)
                          .arg(m_heartbeats));
}

void DiagWidget::checkConsistency()
{
    int expect = m_cbExpect->currentData().toInt();
    if (m_activeCh == 0) {
        m_chWarn->setText("设备活动 CAN 通道：未知（尚未收到 0x8B）");
        m_chWarn->setStyleSheet("");
        return;
    }
    QString s = QString("设备活动 CAN 通道：CAN%1（期望 CAN%2，0x8B 累计 %3 次）")
                    .arg(m_activeCh).arg(expect).arg(m_heartbeats);
    bool ok = (m_activeCh == expect);
    m_chWarn->setText(ok ? s : (s + "  ⚠ 与期望通道不一致，请检查接线"));
    m_chWarn->setStyleSheet(ok ? "color:#1a7f37;" : "color:#c26a00; font-weight:bold;");
}

void DiagWidget::onFrame(quint32 id, quint8 dlc, const QByteArray &data, quint64 tsUs)
{
    QString hex;
    int i, row;
    if (!m_capture) {
        return;
    }
    for (i = 0; i < data.size() && i < (int)dlc; i++) {
        hex += QString("%1 ").arg((quint8)data.at(i), 2, 16, QChar('0')).toUpper();
    }
    quint8 cmd = (quint8)data.at(0);
    row = m_table->rowCount();
    if (row >= 2000) {
        m_table->removeRow(0);
        row = m_table->rowCount();
    }
    m_table->insertRow(row);
    m_table->setItem(row, 0, new QTableWidgetItem(QString::number(tsUs)));
    m_table->setItem(row, 1, new QTableWidgetItem(
        BL_CMD_IS_FROM_DEV(cmd) ? QString("RX 设备") : QString("TX 上位机")));
    m_table->setItem(row, 2, new QTableWidgetItem(
        QString("0x%1").arg(id, 3, 16, QChar('0'))));
    m_table->setItem(row, 3, new QTableWidgetItem(QString::number((int)dlc)));
    m_table->setItem(row, 4, new QTableWidgetItem(hex));
    m_table->setItem(row, 5, new QTableWidgetItem(cmdName(cmd)));
    m_table->scrollToBottom();
    m_total++;
}
