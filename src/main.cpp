// omadiff — show the difference between two files.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "cli.h"
#include "theme.h"
#include "translator.h"

namespace {

struct Launch {
    enum class Mode { Window, Help, Version, Error, Check } mode = Mode::Window;
    QStringList checkArguments;
    QStringList files;
    QString unknown;
};

Launch parseLaunch(int argc, char **argv) {
    Launch launch;
    bool options = true;
    // `omadiff check ...` compares with no window and reads its own options.
    if (argc > 1 && qstrcmp(argv[1], "check") == 0) {
        launch.mode = Launch::Mode::Check;
        for (int i = 2; i < argc; ++i)
            launch.checkArguments << QString::fromLocal8Bit(argv[i]);
        return launch;
    }
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (options && arg == QLatin1String("--")) {
            options = false;
            continue;
        }
        if (options && (arg == QLatin1String("--help") || arg == QLatin1String("-h"))) {
            launch.mode = Launch::Mode::Help;
            continue;
        }
        if (options && (arg == QLatin1String("--version") || arg == QLatin1String("-v"))) {
            launch.mode = Launch::Mode::Version;
            continue;
        }
        if (options && arg == QLatin1String("open"))
            continue;
        if (options && arg.startsWith(QLatin1Char('-'))) {
            launch.mode = Launch::Mode::Error;
            launch.unknown = arg;
            continue;
        }
        launch.files.append(arg);
    }
    return launch;
}

} // namespace

int main(int argc, char *argv[]) {
    const Launch launch = parseLaunch(argc, argv);
    // QGuiApplication aborts with no display before it has seen its arguments,
    // so a command that only prints has to opt out first.
    if (launch.mode != Launch::Mode::Window)
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName("omadiff");
    app.setApplicationVersion("0.3.0");

    // Matches the window to omadiff.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("omadiff");
    app.setWindowIcon(QIcon::fromTheme("omadiff", QIcon(":/omadiff.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    if (launch.mode == Launch::Mode::Check) {
        QTextStream out(stdout);
        QTextStream err(stderr);
        return runCheck(launch.checkArguments, out, err);
    }
    if (launch.mode == Launch::Mode::Help) {
        QTextStream out(stdout);
        out << "omadiff " << app.applicationVersion() << "\n" << Backend::usageText() << "\n";
        return 0;
    }
    if (launch.mode == Launch::Mode::Version) {
        QTextStream out(stdout);
        out << "omadiff " << app.applicationVersion() << "\n";
        return 0;
    }
    if (launch.mode == Launch::Mode::Error) {
        QTextStream err(stderr);
        err << Backend::unknownOption(launch.unknown) << "\n" << Backend::usageText() << "\n";
        return 1;
    }

    Theme theme;
    Backend backend;
    if (launch.files.size() > 2)
        backend.setIgnoredExtra(true);
    if (launch.files.size() == 1) {
        backend.openAgainstHead(launch.files.at(0));
    } else if (launch.files.size() > 1) {
        backend.openPath(0, launch.files.at(0));
        backend.openPath(1, launch.files.at(1));
    }

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("omadiff"), backend.takeImageProvider());
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
