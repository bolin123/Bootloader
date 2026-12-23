# P2 验收：GUI(PackController) 产物 → 上位机 FirmwarePackage::load() 加载 + 与 CLI 逐字节比对
# 工具链：D:/Qt/Qt5.13.2 (Qt 5.13.2 / MinGW 7.3 64-bit)
QT += core
CONFIG += console c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = gui_compat_test
DESTDIR = ../bin

QMAKE_CFLAGS   += -std=c99 -Wall -Wextra -Werror -pedantic
QMAKE_CXXFLAGS += -Wall -Wextra

INCLUDEPATH += ../gui ../core ../../BootloaderTool/src

SOURCES += gui_compat_test.cpp \
           ../gui/PackController.cpp \
           ../../BootloaderTool/src/FirmwarePackage.cpp \
           ../../BootloaderTool/src/Crc32.cpp \
           ../core/blpack_error.c \
           ../core/blpack_crc.c \
           ../core/blpack_platform.c \
           ../core/blpack_image.c \
           ../core/blpack_util.c \
           ../core/blpack_verifier.c \
           ../core/blpack_boot.c \
           ../core/blpack_packer.c \
           ../core/blpack_merge.c \
           ../core/blpack_receipt.c

HEADERS += ../gui/PackController.h \
           ../../BootloaderTool/src/FirmwarePackage.h \
           ../../BootloaderTool/src/Crc32.h \
           ../../BootloaderTool/src/ProtoDefs.h
