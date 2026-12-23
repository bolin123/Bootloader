# 通用 Bootloader 上位机（完整实现：P1~P4）
# 本机工具链：D:/Qt/Qt5.13.2 -> Qt 5.13.2 / MinGW 7.3 64-bit
# 构建：qmake BootloaderTool.pro && mingw32-make
# 线程模型：CanWorker 1ms 循环 + UpgradeController 协议状态机；UI 零 CAN API
QT       += core gui widgets
CONFIG   += c++14 console
TARGET    = BootloaderTool
TEMPLATE = app

DEFINES  += QT_DEPRECATED_WARNINGS
INCLUDEPATH += $$PWD/src $$PWD/thirdparty

SOURCES += \
    src/main.cpp \
    src/MainWindow.cpp \
    src/DiagWidget.cpp \
    src/LogModel.cpp \
    src/UpgradeController.cpp \
    src/FirmwarePackage.cpp \
    src/Crc32.cpp \
    src/CanWorker.cpp \
    src/PcanDriver.cpp

HEADERS += \
    src/MainWindow.h \
    src/DiagWidget.h \
    src/LogModel.h \
    src/UpgradeController.h \
    src/FirmwarePackage.h \
    src/Crc32.h \
    src/CanWorker.h \
    src/PcanDriver.h \
    src/ProtoDefs.h \
    thirdparty/PCANBasic.h

# PCANBasic.dll 通过 QLibrary 运行时加载，无需 .lib；部署到 exe 同目录。
# 本机已装 PEAK 驱动：C:/Windows/System32/PCANBasic.dll（x64，10/10 符号实测可解析）。
# winmm：timeBeginPeriod/timeEndPeriod，用于把 worker 定时精度提到 1 ms。
LIBS    += -lwinmm
DESTDIR  = $$PWD/bin
