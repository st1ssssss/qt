#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    MainWindow w;
    //показываем окно
    w.resize(1680, 860);
    w.show();
    return a.exec();
}
