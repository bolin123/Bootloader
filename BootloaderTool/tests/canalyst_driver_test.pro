QT       += core
CONFIG   += console c++14
TARGET    = canalyst_driver_test
TEMPLATE  = app

INCLUDEPATH += $$PWD/../src $$PWD/../thirdparty

SOURCES += \
    canalyst_driver_test.cpp \
    ../src/CanalystDriver.cpp

HEADERS += \
    ../src/ICanDriver.h \
    ../src/CanalystDriver.h \
    ../thirdparty/ControlCAN.h

DESTDIR = $$PWD/bin

# 运行前先生成桩：
# g++ -x c++ -shared -O2 -o bin/canalyst_mock.dll canalyst_mock.c -I../thirdparty
