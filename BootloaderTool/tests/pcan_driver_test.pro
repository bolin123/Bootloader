QT       += core
CONFIG   += c++14 console
TARGET    = pcan_driver_test
TEMPLATE = app
INCLUDEPATH += $$PWD/../src $$PWD/../thirdparty
SOURCES += \
    pcan_driver_test.cpp \
    ../src/PcanDriver.cpp \
    ../src/FirmwarePackage.cpp \
    ../src/Crc32.cpp
HEADERS += ../src/PcanDriver.h ../src/FirmwarePackage.h ../src/Crc32.h ../src/ProtoDefs.h
DESTDIR  = $$PWD/bin
