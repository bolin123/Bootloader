/**
 * @file    MainWindow.h
 * @brief   blpack GUI 单页（方案 v1.0 §7）
 * @note    左「出厂固化」/ 右「生成升级包」两分组 + 底部共享 nodeId 一致性高亮 + 结果区。
 *          UI 只收集表单与展示，所有动作经 PackController → blpack/core，与 CLI 同源。
 */
#ifndef BLPACK_MAINWINDOW_H
#define BLPACK_MAINWINDOW_H

#include <QWidget>
#include <QString>
#include "PackController.h"

class QComboBox;
class QSpinBox;
class QLineEdit;
class QCheckBox;
class QLabel;
class QPushButton;
class QPlainTextEdit;

class MainWindow : public QWidget
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

private slots:
    void onChipChanged(int);
    void onNodeChanged(int);
    void onBrowseOut();
    void onBrowseBoot();
    void onBrowseApp();
    void onPack();
    void onPackOnly();
    void onInject();
    void onVerify();
    void onInfo();
    void onMerge();
    void onMergeVerify();

private:
    void buildUi();
    PackParams collect(bool withBoot) const;
    void showOutcome(const PackOutcome &out);
    void refreshCrossPending();

    QComboBox     *cmbChip;
    QSpinBox      *spnNode;
    QLineEdit     *edtOutDir;
    QPushButton   *btnOutDir;
    QCheckBox     *chkForce;
    QCheckBox     *chkFull;
    QLabel        *lblPlatform;
    QLabel        *lblNodeCross;

    QLineEdit     *edtBoot;
    QPushButton   *btnBoot;
    QPushButton   *btnInject;

    QLineEdit     *edtApp;
    QPushButton   *btnApp;
    QSpinBox      *spnDevType;
    QSpinBox      *spnVerMaj;
    QSpinBox      *spnVerMin;
    QLineEdit     *edtSn;
    QSpinBox      *spnHw;
    QPushButton   *btnPack;
    QPushButton   *btnPackOnly;
    QPushButton   *btnVerify;
    QPushButton   *btnInfo;
    QPushButton   *btnMerge;
    QPushButton   *btnMergeVerify;

    QLabel        *lblState;
    QLineEdit     *edtFwPath;
    QLineEdit     *edtBootPath;
    QLineEdit     *edtMergePath;
    QLineEdit     *edtReceipt;
    QPlainTextEdit *edtResult;
};

#endif /* BLPACK_MAINWINDOW_H */
