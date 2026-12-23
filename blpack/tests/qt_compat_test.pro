# blpack 产物 → 上位机 FirmwarePackage::load() 交叉验收
# 工具链：D:/Qt/Qt5.13.2 (Qt 5.13.2 / MinGW 7.3 64-bit)
QT += core
CONFIG += console c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = qt_compat_test
DESTDIR = ../bin

INCLUDEPATH += ../../BootloaderTool/src ../core

SOURCES += qt_compat_test.cpp \
           ../../BootloaderTool/src/FirmwarePackage.cpp \
           ../../BootloaderTool/src/Crc32.cpp

HEADERS += ../../BootloaderTool/src/FirmwarePackage.h \
           ../../BootloaderTool/src/Crc32.h \
           ../../BootloaderTool/src/ProtoDefs.h
