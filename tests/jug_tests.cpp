#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "camera.h"
#include "waterline.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class JugTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void startsFullAndFresh() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        QCOMPARE(backend.waterPercent(), 100);
        QCOMPARE(backend.glassesLeft(), 8);
        QCOMPARE(backend.batteryPercent(), 100);
        QCOMPARE(backend.filterPercent(), 100);
        QCOMPARE(backend.filterDaysLeft(), 90);
        QVERIFY(!backend.canUndo());
    }

    void pouringDrainsAllThree() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        backend.pour(250);
        QCOMPARE(backend.waterMl(), 3250);
        QCOMPARE(backend.waterPercent(), 93);
        QCOMPARE(backend.batteryMlLeft(), Backend::BatteryMl - 250);
        QCOMPARE(backend.filterMlLeft(), Backend::FilterMl - 250);
        // Some is gone, so neither reads as full any more.
        QCOMPARE(backend.batteryPercent(), 99);
        QCOMPARE(backend.filterPercent(), 99);
    }

    void pouringStopsAtAnEmptyTank() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        backend.pour(3400);
        backend.pour(250);
        QCOMPARE(backend.waterMl(), 0);
        QCOMPARE(backend.waterPercent(), 0);
        // Only the 100 ml that was there went through the pump and filter.
        QCOMPARE(backend.batteryMlLeft(), Backend::BatteryMl - 3500);
        QCOMPARE(backend.filterMlLeft(), Backend::FilterMl - 3500);
        QSignalSpy changes(&backend, &Backend::changed);
        backend.pour(250);
        QCOMPARE(changes.count(), 0);
    }

    void refillChargeAndFilterResetTheirOwnLevel() {
        QTemporaryDir dir;
        QDate today(2026, 1, 1);
        Backend backend(dir.filePath("state.json"), [&] { return today; });
        backend.pour(1000);
        today = today.addDays(30);

        backend.refill();
        QCOMPARE(backend.waterMl(), 3500);
        QCOMPARE(backend.batteryMlLeft(), Backend::BatteryMl - 1000);

        backend.charged();
        QCOMPARE(backend.batteryPercent(), 100);
        QCOMPARE(backend.filterMlLeft(), Backend::FilterMl - 1000);
        QCOMPARE(backend.filterDaysLeft(), 60);

        backend.newFilter();
        QCOMPARE(backend.filterPercent(), 100);
        QCOMPARE(backend.filterDaysLeft(), 90);
    }

    void filterIsSpentByAgeOrVolumeWhicheverComesFirst() {
        QTemporaryDir dir;
        QDate today(2026, 1, 1);
        Backend backend(dir.filePath("state.json"), [&] { return today; });
        today = today.addDays(45);
        QCOMPARE(backend.filterPercent(), 50);
        QCOMPARE(backend.filterDaysLeft(), 45);
        today = today.addDays(200);
        QCOMPARE(backend.filterPercent(), 0);
        QCOMPARE(backend.filterDaysLeft(), 0);
    }

    void undoAndRedoStepThroughActions() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        // A refill of a full tank changes nothing, so it leaves nothing to undo.
        backend.refill();
        QVERIFY(!backend.canUndo());

        backend.pour(250);
        backend.pour(500);
        backend.undo();
        QCOMPARE(backend.waterMl(), 3250);
        QVERIFY(backend.canRedo());
        backend.redo();
        QCOMPARE(backend.waterMl(), 2750);
        backend.undo();
        backend.undo();
        QCOMPARE(backend.waterMl(), 3500);
        QCOMPARE(backend.batteryPercent(), 100);
        QVERIFY(!backend.canUndo());
        // A new action drops what could have been redone.
        backend.pour(250);
        QVERIFY(!backend.canRedo());
    }

    void stateSurvivesARestart() {
        QTemporaryDir dir;
        const QString path = dir.filePath("nested/state.json");
        {
            Backend backend(path, [] { return QDate(2026, 1, 1); });
            backend.pour(750);
            backend.undo();
            QVERIFY(backend.saveError().isEmpty());
        }
        Backend later(path, [] { return QDate(2026, 1, 11); });
        // The undo was saved too.
        QCOMPARE(later.waterMl(), 3500);
        QCOMPARE(later.filterDaysLeft(), 80);
    }

    void damagedStateIsKeptInRange() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("state.json"), R"({"waterMl": 99999, "batteryUsedMl": -5, "filterSince": "nonsense"})"));
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        QCOMPARE(backend.waterMl(), 3500);
        QCOMPARE(backend.batteryPercent(), 100);
        QCOMPARE(backend.filterDaysLeft(), 90);
    }

    void aFailedSaveIsReported() {
        QTemporaryDir dir;
        // A file where the folder should be: the state can't be written.
        QVERIFY(write(dir.filePath("blocked"), "x"));
        Backend backend(dir.filePath("blocked/state.json"), [] { return QDate(2026, 1, 1); });
        backend.pour(250);
        QVERIFY(!backend.saveError().isEmpty());
    }

    void cameraReadingCorrectsTheEstimate() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        // Close to the estimate: a wobble, not a pour.
        backend.cameraSaw(0.98);
        QCOMPARE(backend.waterMl(), 3500);
        QVERIFY(!backend.canUndo());
        // Lower: that water went through the pump and the filter.
        backend.cameraSaw(0.7);
        QCOMPARE(backend.waterMl(), 2450);
        QCOMPARE(backend.batteryMlLeft(), Backend::BatteryMl - 1050);
        QCOMPARE(backend.filterMlLeft(), Backend::FilterMl - 1050);
        // Higher: a refill, which wears nothing.
        backend.cameraSaw(0.9);
        QCOMPARE(backend.waterMl(), 3150);
        QCOMPARE(backend.filterMlLeft(), Backend::FilterMl - 1050);
    }

    void aCameraReadingFarFromTheEstimateWaitsToBeAccepted() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        // The jug's foot read as a water line: nothing moves by itself.
        backend.cameraSaw(0.05);
        QCOMPARE(backend.waterMl(), 3500);
        QCOMPARE(backend.cameraDoubtPercent(), 5);
        QVERIFY(!backend.canUndo());
        // A believable reading after it clears the question.
        backend.cameraSaw(0.98);
        QCOMPARE(backend.cameraDoubtPercent(), -1);
        backend.acceptCamera();
        QCOMPARE(backend.waterMl(), 3500);
        // Accepted, it counts as any other pour.
        backend.cameraSaw(0.5);
        backend.acceptCamera();
        QCOMPARE(backend.cameraDoubtPercent(), -1);
        QCOMPARE(backend.waterMl(), 1750);
        QCOMPARE(backend.filterMlLeft(), Backend::FilterMl - 1750);
    }

    void waterlineFindsALevelEdge() {
        // Lit plastic above, water below, with the surface at row 300 of 401.
        const int width = 100, height = 401;
        QByteArray strip(width * height, char(90));
        for (int y = 300; y < height; ++y)
            memset(strip.data() + y * width, 30, width);
        const auto level = Waterline::level(strip, width);
        QVERIFY(level.has_value());
        QVERIFY(std::abs(*level - 0.25) < 0.02);
        // The same edge inside a range known to hold a fixed line is not water.
        QVERIFY(!Waterline::level(strip, width, {{280, 320}}).has_value());
    }

    void waterlineIgnoresWhatIsNotLevelOrNotLit() {
        const int width = 100, height = 401;
        // Evenly lit, or dark all the way down: nothing to see.
        QVERIFY(!Waterline::level(QByteArray(width * height, char(90)), width).has_value());
        QVERIFY(!Waterline::level(QByteArray(width * height, char(8)), width).has_value());
        // A slanted dark band, as the handle is, crosses each column elsewhere.
        QByteArray handle(width * height, char(90));
        for (int x = 0; x < width; ++x)
            for (int y = 150 + x; y < 220 + x; ++y)
                handle[y * width + x] = char(6);
        QVERIFY(!Waterline::level(handle, width).has_value());
        // A lamp's glow fading out over many rows is not an edge either.
        QByteArray fade(width * height, char(0));
        for (int y = 0; y < height; ++y)
            memset(fade.data() + y * width, 120 - y * 100 / height, width);
        QVERIFY(!Waterline::level(fade, width).has_value());
    }

    void waterlineReadsARealTank() {
        // Two frames of the backlit jug about a fifth full, and one of it
        // unlit, where only the window sill behind it draws a line.
        // The lid's edge, the sill, and the jug's base are lines that never move.
        const QList<QPair<int, int>> fixedLines{{0, 45}, {240, 280}, {590, 612}};
        QFile lit(QFINDTESTDATA("data/tank-100x613x2.gray"));
        QVERIFY(lit.open(QIODevice::ReadOnly));
        const QByteArray frames = lit.readAll();
        for (const QByteArray &frame : {frames.left(61300), frames.mid(61300)}) {
            const auto level = Waterline::level(frame, 100, fixedLines);
            QVERIFY(level.has_value());
            QVERIFY2(*level > 0.2 && *level < 0.3, qPrintable(QString::number(*level)));
        }
        QFile unlit(QFINDTESTDATA("data/unlit-100x613.gray"));
        QVERIFY(unlit.open(QIODevice::ReadOnly));
        QVERIFY(!Waterline::level(unlit.readAll(), 100, fixedLines).has_value());
    }

    void cameraIsOffWithoutACalibration() {
        QTemporaryDir dir;
        Camera camera(dir.filePath("camera.json"));
        QVERIFY(!camera.enabled());
        QSignalSpy changes(&camera, &Camera::changed);
        camera.read();
        QCOMPARE(changes.count(), 0);
    }

    void cameraReadsTheLevelThroughFfmpeg() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("camera.json"),
                      R"({"device": "/dev/video9", "width": 1920, "height": 1080, "x": 860, "w": 100,
                          "yFull": 380, "yEmpty": 957, "ignore": [[345, 390], [585, 625], [935, 957]]})"));
        // An ffmpeg that answers with the saved frames, and notes how it was asked.
        const QString ffmpeg = dir.filePath("ffmpeg");
        QVERIFY(write(ffmpeg, "#!/bin/bash\necho \"$@\" > '" + dir.path().toUtf8() + "/asked'\ncat '"
                                  + QFINDTESTDATA("data/tank-100x613x2.gray").toUtf8() + "'\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        Camera camera(dir.filePath("camera.json"), ffmpeg);
        QVERIFY(camera.enabled());
        QSignalSpy levels(&camera, &Camera::levelRead);
        camera.read();
        QTRY_COMPARE(levels.count(), 1);
        QCOMPARE(camera.state(), Camera::Seen);
        QVERIFY2(camera.percent() >= 22 && camera.percent() <= 28, qPrintable(QString::number(camera.percent())));
        QFile asked(dir.filePath("asked"));
        QVERIFY(asked.open(QIODevice::ReadOnly));
        const QByteArray arguments = asked.readAll();
        QVERIFY(arguments.contains("-i /dev/video9"));
        QVERIFY(arguments.contains("crop=100:613:860:345"));
    }

    void cameraSaysWhenItCannotSeeOrCannotRun() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("camera.json"),
                      R"({"device": "/dev/video9", "width": 1920, "height": 1080, "x": 860, "w": 100,
                          "yFull": 380, "yEmpty": 957, "ignore": [[345, 390], [585, 625], [935, 957]]})"));
        const QString ffmpeg = dir.filePath("ffmpeg");
        const QByteArray unlit = QFINDTESTDATA("data/unlit-100x613.gray").toUtf8();
        QVERIFY(write(ffmpeg, "#!/bin/bash\ncat '" + unlit + "' '" + unlit + "'\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        {
            Camera camera(dir.filePath("camera.json"), ffmpeg);
            QSignalSpy levels(&camera, &Camera::levelRead);
            camera.read();
            QTRY_COMPARE(camera.state(), Camera::NotSeen);
            QCOMPARE(levels.count(), 0);
        }
        QVERIFY(write(ffmpeg, "#!/bin/bash\necho 'chatter' >&2\necho '/dev/video9: Device or resource busy' >&2\nexit 1\n"));
        {
            Camera camera(dir.filePath("camera.json"), ffmpeg);
            camera.read();
            QTRY_COMPARE(camera.state(), Camera::Failed);
            QCOMPARE(camera.error(), QString("/dev/video9: Device or resource busy"));
        }
        Camera missing(dir.filePath("camera.json"), dir.filePath("no-such-ffmpeg"));
        missing.read();
        QTRY_COMPARE(missing.state(), Camera::Failed);
    }

    void cameraIsAimedByMarkingTheTank() {
        QTemporaryDir dir;
        // An ffmpeg that writes a picture where it is told to: its last argument.
        const QString ffmpeg = dir.filePath("ffmpeg");
        QVERIFY(write(ffmpeg, "#!/bin/bash\necho picture > \"${@: -1}\"\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        Camera camera(dir.filePath("nested/camera.json"), ffmpeg);
        QVERIFY(!camera.enabled());
        QSignalSpy pictures(&camera, &Camera::snapshotChanged);
        camera.takeSnapshot();
        QTRY_VERIFY(!camera.snapshot().isEmpty());
        QVERIFY(QFileInfo::exists(camera.snapshot().toLocalFile()));
        QVERIFY(camera.snapshotError().isEmpty());

        // Too small a box is refused and changes nothing.
        QVERIFY(!camera.calibrate(0.5, 0.5, 0.001, 0.01));
        QVERIFY(!camera.enabled());

        // A wide box is read from its middle hundred columns.
        QVERIFY(camera.calibrate(0.5, 0.25, 0.125, 0.5));
        QVERIFY(camera.enabled());
        const QJsonObject saved = readCatalog(dir.filePath("nested/camera.json"));
        QCOMPARE(saved.value("x").toInt(), 960 + 70);
        QCOMPARE(saved.value("w").toInt(), 100);
        QCOMPARE(saved.value("yFull").toInt(), 270);
        QCOMPARE(saved.value("yEmpty").toInt(), 809);

        // And it holds for the next start.
        Camera later(dir.filePath("nested/camera.json"), ffmpeg);
        QVERIFY(later.enabled());
    }

    void cameraLearnsWhereFullIs() {
        QTemporaryDir dir;
        // The full mark is set at row 400, but the brim-full surface shows at
        // row 385 of the picture: row 20 of a strip that starts 35 rows above.
        QVERIFY(write(dir.filePath("camera.json"),
                      R"({"device": "/dev/video9", "width": 1920, "height": 1080, "x": 800, "w": 100,
                          "yFull": 400, "yEmpty": 700})"));
        const int width = 100, height = 700 - 365 + 1;
        QByteArray frame(width * height, char(90));
        for (int y = 20; y < height; ++y)
            memset(frame.data() + y * width, 30, width);
        QVERIFY(write(dir.filePath("frames"), frame + frame));
        const QString ffmpeg = dir.filePath("ffmpeg");
        QVERIFY(write(ffmpeg, "#!/bin/bash\ncat '" + dir.filePath("frames").toUtf8() + "'\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        // An ordinary reading sees a full tank and leaves the mark alone.
        Camera camera(dir.filePath("camera.json"), ffmpeg);
        QSignalSpy levels(&camera, &Camera::levelRead);
        camera.read();
        QTRY_COMPARE(levels.count(), 1);
        QCOMPARE(camera.percent(), 100);
        QCOMPARE(readCatalog(dir.filePath("camera.json")).value("yFull").toInt(), 400);

        // Told the tank is full, it moves the mark to the surface.
        camera.learnFull();
        QTRY_COMPARE(levels.count(), 2);
        QCOMPARE(camera.percent(), 100);
        const int learned = readCatalog(dir.filePath("camera.json")).value("yFull").toInt();
        QVERIFY2(std::abs(learned - 385) <= 3, qPrintable(QString::number(learned)));
    }

    void cameraDoesNotLearnFullFromALowTank() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("camera.json"),
                      R"({"device": "/dev/video9", "width": 1920, "height": 1080, "x": 860, "w": 100,
                          "yFull": 380, "yEmpty": 957, "ignore": [[345, 390], [585, 625], [935, 957]]})"));
        const QString ffmpeg = dir.filePath("ffmpeg");
        QVERIFY(write(ffmpeg, "#!/bin/bash\ncat '" + QFINDTESTDATA("data/tank-100x613x2.gray").toUtf8() + "'\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Camera camera(dir.filePath("camera.json"), ffmpeg);
        QSignalSpy levels(&camera, &Camera::levelRead);
        // A quarter-full tank called full is a slip of the key, not a new mark.
        camera.learnFull();
        QTRY_COMPARE(levels.count(), 1);
        QVERIFY(camera.percent() < 30);
        QCOMPARE(readCatalog(dir.filePath("camera.json")).value("yFull").toInt(), 380);
    }

    void cameraWatchesAndFollowsTheLevel() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("camera.json"),
                      R"({"device": "/dev/video9", "width": 1920, "height": 1080, "x": 800, "w": 100,
                          "yFull": 400, "yEmpty": 700})"));
        // Pictures of a tank at rest half full, then one of a hand in the way,
        // then at rest a quarter full. The camera stays open afterwards.
        const int width = 100, height = 700 - 365 + 1;
        auto tank = [&](int surfaceRow) {
            QByteArray frame(width * height, char(90));
            for (int y = surfaceRow - 365; y < height; ++y)
                memset(frame.data() + y * width, 30, width);
            return frame;
        };
        const QByteArray half = tank(550), quarter = tank(625), hand(width * height, char(8));
        QVERIFY(write(dir.filePath("frames"), half + half + half + half + half + hand + quarter + quarter + quarter));
        const QString ffmpeg = dir.filePath("ffmpeg");
        QVERIFY(write(ffmpeg, "#!/bin/bash\necho \"$@\" > '" + dir.path().toUtf8() + "/asked'\ncat '"
                                  + dir.filePath("frames").toUtf8() + "'\nexec sleep 30\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        Camera camera(dir.filePath("camera.json"), ffmpeg);
        QList<int> seen;
        connect(&camera, &Camera::levelRead, this, [&](double level) { seen << qRound(level * 100); });
        camera.watch();
        // Watching again while it runs starts nothing new.
        camera.watch();
        QTRY_VERIFY(seen.contains(25));
        // The first two pictures were warm-up, so half was seen once, from
        // three; the hand and the frames mixed with it were never a level.
        QCOMPARE(seen, (QList<int>{50, 25}));
        QCOMPARE(camera.state(), Camera::Seen);
        QFile asked(dir.filePath("asked"));
        QVERIFY(asked.open(QIODevice::ReadOnly));
        QVERIFY(asked.readAll().contains("fps=1,format=gray,crop=100:336:800:365"));

        // Lending the webcam to the aiming picture ends the watch.
        camera.stopWatching();
        QCOMPARE(camera.state(), Camera::Seen);
    }

    void cameraSaysWhenTheWatchEnds() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("camera.json"),
                      R"({"device": "/dev/video9", "width": 1920, "height": 1080, "x": 800, "w": 100,
                          "yFull": 400, "yEmpty": 700})"));
        const QString ffmpeg = dir.filePath("ffmpeg");
        QVERIFY(write(ffmpeg, "#!/bin/bash\necho '/dev/video9: No such device' >&2\nexit 1\n"));
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Camera camera(dir.filePath("camera.json"), ffmpeg);
        camera.watch();
        QTRY_COMPARE(camera.state(), Camera::Failed);
        QCOMPARE(camera.error(), QString("/dev/video9: No such device"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("state.json"), [] { return QDate(2026, 1, 1); });
        // No calibration: the window test never touches a webcam.
        Camera camera(dir.filePath("camera.json"), dir.filePath("no-such-ffmpeg"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("camera", &camera);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto text = [&](const QString &name) {
            auto *label = item(window->contentItem(), name);
            return label ? label->property("text").toString() : QString("no such item: " + name);
        };
        QCOMPARE(text("waterPercent"), QString("100%"));
        QCOMPARE(text("waterDetail"), QString("3.5 L left"));
        QCOMPARE(text("waterSub"), QString("8 glasses left"));
        QCOMPARE(text("batteryDetail"), QString("105 L left"));
        QCOMPARE(text("filterSub"), QString("90 days left"));

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(text("waterPercent"), QString("88%"));
        QCOMPARE(text("waterDetail"), QString("3.1 L left"));
        QCOMPARE(text("waterSub"), QString("7 glasses left"));
        QTest::keyClick(window, Qt::Key_B);
        QCOMPARE(backend.waterMl(), 2570);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(backend.waterMl(), 3070);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(backend.waterMl(), 2570);
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(text("waterPercent"), QString("100%"));
        QTest::keyClick(window, Qt::Key_C);
        QCOMPARE(text("batteryPercent"), QString("100%"));
        QTest::keyClick(window, Qt::Key_F);
        QCOMPARE(text("filterPercent"), QString("100%"));

        // The caption reads on the accent: black on the fallback yellow.
        auto *button = item(window->contentItem(), "pourButton");
        QVERIFY(button);
        QCOMPARE(button->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // An empty tank has nothing to pour, and one glass reads in the singular.
        backend.pour(3070);
        QCOMPARE(text("waterSub"), QString("1 glass left"));
        QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene(QPointF(20, 20)).toPoint());
        QCOMPARE(text("waterPercent"), QString("0%"));
        QVERIFY(!button->property("enabled").toBool());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Aiming opens on A and, with no camera to be had, says so.
        auto *aim = window->findChild<QObject *>("aim");
        QVERIFY(aim);
        QTest::keyClick(window, Qt::Key_A);
        QTRY_VERIFY(aim->property("opened").toBool());
        const int before = backend.waterMl();
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(backend.waterMl(), before);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!aim->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(JugTests)
#include "jug_tests.moc"
