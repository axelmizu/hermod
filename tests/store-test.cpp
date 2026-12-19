// Runs a QML test (tests/store-test.qml) against qml/Store.qml, alone in a
// throwaway module (StoreUnderTest), with its database in a throwaway folder.
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QTextStream>
#include <QUrl>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc < 3) {
        QTextStream(stderr) << "usage: store-test tests/store-test.qml qml/Store.qml" << Qt::endl;
        return 2;
    }
    QTemporaryDir storage;
    const QString module = storage.path() + QStringLiteral("/modules/StoreUnderTest");
    QDir().mkpath(module);
    QFile qmldir(module + QStringLiteral("/qmldir"));
    if (!QFile::copy(QString::fromLocal8Bit(argv[2]), module + QStringLiteral("/Store.qml")) || !qmldir.open(QIODevice::WriteOnly)) {
        QTextStream(stderr) << "can't copy Store.qml" << Qt::endl;
        return 2;
    }
    qmldir.write("module StoreUnderTest\nsingleton Store 1.0 Store.qml\n");
    qmldir.close();
    QQmlEngine engine;
    engine.addImportPath(storage.path() + QStringLiteral("/modules"));
    engine.setOfflineStoragePath(storage.path() + QStringLiteral("/storage"));
    QQmlComponent component(&engine, QUrl::fromLocalFile(QDir().absoluteFilePath(QString::fromLocal8Bit(argv[1]))));
    QObject *test = component.create();
    if (!test) {
        QTextStream(stderr) << component.errorString() << Qt::endl;
        return 2;
    }
    const int failures = test->property("failures").toInt();
    const bool finished = test->property("finished").toBool();
    QTextStream out(stdout);
    out << test->property("report").toString();
    if (!finished)
        out << "FAILED: the test stopped early" << Qt::endl;
    else if (failures)
        out << "FAILED: " << failures << Qt::endl;
    else
        out << "all passed" << Qt::endl;
    delete test;
    return failures || !finished ? 1 : 0;
}
