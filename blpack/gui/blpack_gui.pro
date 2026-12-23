# blpack GUI（方案 v1.0 §9 P2）
# 工具链：D:/Qt/Qt5.13.2 -> Qt 5.13.2 / MinGW 7.3 64-bit
# 构建：qmake blpack_gui.pro && mingw32-make
# GUI 与 CLI 共用 blpack/core（同一份 C99 源码），输出自检复用上位机 FirmwarePackage.cpp。
QT += core gui widgets
CONFIG += c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = blpack_gui
DESTDIR = $$PWD/../bin

QMAKE_CFLAGS   += -std=c99 -Wall -Wextra -Werror -pedantic
QMAKE_CXXFLAGS += -Wall -Wextra

INCLUDEPATH += $$PWD/../core $$PWD/../../BootloaderTool/src

SOURCES += $$PWD/main.cpp \
           $$PWD/MainWindow.cpp \
           $$PWD/PackController.cpp \
           $$PWD/../../BootloaderTool/src/FirmwarePackage.cpp \
           $$PWD/../../BootloaderTool/src/Crc32.cpp \
           $$PWD/../core/blpack_error.c \
           $$PWD/../core/blpack_crc.c \
           $$PWD/../core/blpack_platform.c \
           $$PWD/../core/blpack_image.c \
           $$PWD/../core/blpack_util.c \
           $$PWD/../core/blpack_verifier.c \
           $$PWD/../core/blpack_boot.c \
           $$PWD/../core/blpack_packer.c \
           $$PWD/../core/blpack_merge.c \
           $$PWD/../core/blpack_receipt.c

HEADERS += $$PWD/MainWindow.h \
           $$PWD/PackController.h \
           $$PWD/../../BootloaderTool/src/FirmwarePackage.h \
           $$PWD/../../BootloaderTool/src/Crc32.h \
           $$PWD/../../BootloaderTool/src/ProtoDefs.h \
           $$PWD/../core/blpack_error.h \
           $$PWD/../core/blpack_crc.h \
           $$PWD/../core/blpack_platform.h \
           $$PWD/../core/blpack_image.h \
           $$PWD/../core/blpack_util.h \
           $$PWD/../core/blpack_verifier.h \
           $$PWD/../core/blpack_boot.h \
           $$PWD/../core/blpack_packer.h \
           $$PWD/../core/blpack_merge.h \
           $$PWD/../core/blpack_receipt.h
