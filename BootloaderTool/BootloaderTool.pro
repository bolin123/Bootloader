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
    src/PcanDriver.cpp \
    src/CanalystDriver.cpp

HEADERS += \
    src/MainWindow.h \
    src/DiagWidget.h \
    src/LogModel.h \
    src/UpgradeController.h \
    src/FirmwarePackage.h \
    src/Crc32.h \
    src/CanWorker.h \
    src/PcanDriver.h \
    src/CanalystDriver.h \
    src/ICanDriver.h \
    src/ProtoDefs.h \
    thirdparty/PCANBasic.h \
    thirdparty/ControlCAN.h

# 两个厂商 DLL 都通过 QLibrary 运行时加载，无需 .lib；部署到 exe 同目录。
# PCAN       : C:/Windows/System32/PCANBasic.dll（x64，PEAK 驱动自带）
# CANalyst-2 : 二次开发库文件/x64/ControlCAN.dll（x64！例程 CAN/ 目录里那份是 32 位，
#              64 位进程加载不了，必须拷 x64 版到 bin/）
# winmm：timeBeginPeriod/timeEndPeriod，用于把 worker 定时精度提到 1 ms。
LIBS    += -lwinmm
DESTDIR  = $$PWD/bin
