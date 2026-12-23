/**
 * @file    main.cpp
 * @brief   blpack GUI 入口（Qt 5.13.2 / MinGW 7.3 64-bit）
 */
#include <QApplication>
#include "MainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("blpack"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    MainWindow w;
    w.show();
    return app.exec();
}
