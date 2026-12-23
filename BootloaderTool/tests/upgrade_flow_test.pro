QT       += core
CONFIG   += console c++14
TARGET    = upgrade_flow_test
TEMPLATE  = app

INCLUDEPATH += $$PWD/../src $$PWD/../thirdparty

SOURCES += \
    upgrade_flow_test.cpp \
    $$PWD/../src/UpgradeController.cpp \
    $$PWD/../src/FirmwarePackage.cpp \
    $$PWD/../src/Crc32.cpp

HEADERS += \
    $$PWD/../src/UpgradeController.h

DESTDIR = $$PWD/bin
