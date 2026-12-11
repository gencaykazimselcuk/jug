// jug — estimated water, battery and filter levels of a Waterdrop filter jug.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <cstdio>

#include "backend.h"
#include "camera.h"
#include "theme.h"
#include "translator.h"

// `jug read` reads the camera once and prints what it saw, and `jug watch`
// keeps printing as the level settles, with no window: the way to check the
// camera's aim and calibration from a terminal.
static int readCamera(int argc, char *argv[], bool watch) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("jug");
    Camera camera;
    if (!camera.enabled()) {
        fprintf(stderr, "no calibration in ~/.config/jug/camera.json; aim the camera with A in the app\n");
        return 1;
    }
    QObject::connect(&camera, &Camera::levelRead, &app, [&](double level) {
        printf("water at %d%%\n", qRound(level * 100));
        fflush(stdout);
    });
    QObject::connect(&camera, &Camera::changed, &app, [&] {
        if (camera.state() == Camera::NotSeen)
            fprintf(stderr, "no water line in view\n");
        else if (camera.state() == Camera::Failed)
            fprintf(stderr, "camera not working: %s\n", qPrintable(camera.error()));
        if (!watch || camera.state() == Camera::Failed)
            app.exit(camera.state() == Camera::Seen ? 0 : 1);
    });
    if (watch)
        camera.watch();
    else
        camera.read();
    return app.exec();
}

int main(int argc, char *argv[]) {
    if (argc == 2 && (qstrcmp(argv[1], "read") == 0 || qstrcmp(argv[1], "watch") == 0))
        return readCamera(argc, argv, qstrcmp(argv[1], "watch") == 0);

    QGuiApplication app(argc, argv);
    app.setApplicationName("jug");
    app.setApplicationVersion("0.1.0");

    // Matches the window to jug.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("jug");
    app.setWindowIcon(QIcon::fromTheme("jug", QIcon(":/jug.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    // A look at the window presses keys, which must not log pours in the
    // user's own state, so it works on a throwaway one.
    QTemporaryDir lookState;
    const bool look = qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT");
    Backend backend(look ? lookState.filePath("state.json") : QString());
    // No calibration there, so a look never switches the webcam on.
    Camera camera(look ? lookState.filePath("camera.json") : QString());
    QObject::connect(&camera, &Camera::levelRead, &backend, &Backend::cameraSaw);
    QObject::connect(&backend, &Backend::refillLogged, &camera, &Camera::learnFull);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("camera", &camera);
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
