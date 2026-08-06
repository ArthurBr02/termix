#include "app/MainWindow.hpp"

#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    termix::MainWindow window;
    window.show();

    return QApplication::exec();
}
