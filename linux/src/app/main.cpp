#include "app/MainWindow.hpp"

#include <QApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    // Les libellés standard de Qt (Annuler, Fermer, Oui…) viennent de ses propres traductions.
    // Absentes, l'app reste utilisable en anglais sur ces boutons-là seulement.
    QTranslator translator;
    if (translator.load(
            QLocale::system(), QStringLiteral("qtbase"), QStringLiteral("_"),
            QLibraryInfo::path(QLibraryInfo::TranslationsPath)
        )) {
        QApplication::installTranslator(&translator);
    }

    termix::MainWindow window;
    window.show();

    return QApplication::exec();
}
