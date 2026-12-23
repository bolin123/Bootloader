QT       += core
CONFIG   += console c++14
TARGET    = can_worker_test
TEMPLATE  = app

INCLUDEPATH += $$PWD/../src $$PWD/../thirdparty

SOURCES += \
    can_worker_test.cpp \
    $$PWD/../src/CanWorker.cpp \
    $$PWD/../src/UpgradeController.cpp \
    $$PWD/../src/PcanDriver.cpp \
    $$PWD/../src/CanalystDriver.cpp \
    $$PWD/../src/FirmwarePackage.cpp \
    $$PWD/../src/Crc32.cpp

HEADERS += \
    $$PWD/../src/CanWorker.h \
    $$PWD/../src/UpgradeController.h

LIBS    += -lwinmm
DESTDIR  = $$PWD/bin
