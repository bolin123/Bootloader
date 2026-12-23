/**
 * @file    DiagWidget.h
 * @brief   诊断 / 总线监视页（U-06 / U-07，只读监视 + 重置）
 * @note    方案 v1.0 §6.1。原始帧表默认暂停，最近 2000 帧环形缓冲。
 */
#ifndef DIAG_WIDGET_H
#define DIAG_WIDGET_H

#include <QWidget>

class QTableWidget;
class QLabel;
class QComboBox;
class QPushButton;

class DiagWidget : public QWidget
{
    Q_OBJECT
public:
    explicit DiagWidget(QWidget *parent = 0);

    /** 原始帧采集开关（默认 false，勾选框联动） */
    void setFrameCapture(bool on);
    bool frameCapture() const;

    void setBusStats(quint32 rx, quint32 tx, quint32 errors);
    void setHeartbeat(int activeCh, int heartbeats);
    void setSessionInfo(quint32 token, quint8 nodeId, const QString &channel,
                        int state);
    void resetCount();

public slots:
    void onFrame(quint32 id, quint8 dlc, const QByteArray &data, quint64 tsUs);

signals:
    /** 已由 MainWindow 做过二次确认，worker 执行 CAN_Reset */
    void resetBusRequested();
    void frameCaptureChanged(bool on);

private slots:
    void onClearClicked();
    void onResetClicked();
    void onCaptureToggled(bool on);

private:
    void checkConsistency();
    static QString cmdName(quint8 cmd);

    QTableWidget *m_table;
    QLabel       *m_bus;
    QLabel       *m_chWarn;
    QLabel       *m_session;
    QComboBox    *m_cbExpect;
    QPushButton  *m_btnClear;
    QPushButton  *m_btnReset;
    QPushButton  *m_btnCapture;
    quint32       m_total;
    bool          m_capture;
    int           m_activeCh;      /* 1=CAN1 / 2=CAN2，0=未收到 0x8B */
    int           m_heartbeats;
    quint32       m_rx, m_tx, m_err;
};

#endif /* DIAG_WIDGET_H */
