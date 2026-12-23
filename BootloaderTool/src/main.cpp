/**
 * @file    main.cpp
 * @brief   程序入口（P1）
 */
#include <QApplication>
#include "MainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QString("BootloaderTool"));
    app.setOrganizationName(QString("VKEEN"));

    MainWindow w;
    w.show();
    return app.exec();
}
