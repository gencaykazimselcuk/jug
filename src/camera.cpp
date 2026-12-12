#include "camera.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

#include "waterline.h"

namespace {

// The surface tilts a few rows per hundred columns with the camera's angle,
// so the level is read from a strip no wider than this.
constexpr int StripWidth = 100;
// Rows read above the full mark, so a brim-full tank's surface is in view
// and the full mark can be learned when it turns out to sit higher.
constexpr int Headroom = 35;
// How far below the full mark a surface may be and still be taken as "full".
constexpr int LearnBelow = 80;
// The share of the tank, from its floor up, where a line is not trusted.
constexpr double FloorShare = 0.04;

// ffmpeg's last line names the trouble: no such device, device busy.
QString lastLine(QProcess &process, const QString &fallback) {
    const QString said = QString::fromUtf8(process.readAllStandardError()).trimmed();
    return said.isEmpty() ? fallback : said.section('\n', -1);
}

} // namespace

Camera::Camera(const QString &calibrationPath, const QString &ffmpeg, QObject *parent)
    : QObject(parent), m_path(calibrationPath), m_ffmpeg(ffmpeg) {
    if (m_path.isEmpty())
        m_path = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/camera.json";
    m_snapshotPath = QDir::temp().filePath(QString("jug-snapshot-%1.jpg").arg(QCoreApplication::applicationPid()));
    load();

    // A camera that never answers must not leave the app waiting.
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(20000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_reader.kill();
        m_photographer.kill();
    });
    connect(&m_reader, &QProcess::finished, this, &Camera::readFinished);
    connect(&m_reader, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            set(Failed, 0, m_ffmpeg);
        }
    });
    // Watching: a picture a second for as long as the process lives.
    connect(&m_stream, &QProcess::readyReadStandardOutput, this, &Camera::streamed);
    connect(&m_stream, &QProcess::finished, this, [this] {
        m_stall.stop();
        streamed();
        if (!m_stopping)
            set(Failed, 0, lastLine(m_stream, m_device));
    });
    connect(&m_stream, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            set(Failed, 0, m_ffmpeg);
    });
    // A camera that stops sending is unplugged or stuck; say so rather than
    // show the last level for ever.
    m_stall.setSingleShot(true);
    m_stall.setInterval(15000);
    connect(&m_stall, &QTimer::timeout, &m_stream, &QProcess::kill);
    connect(&m_photographer, &QProcess::finished, this, &Camera::snapshotFinished);
    connect(&m_photographer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            m_snapshotError = m_ffmpeg;
            emit snapshotChanged();
        }
    });
}

Camera::~Camera() {
    for (QProcess *process : {&m_reader, &m_photographer, &m_stream}) {
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
    }
    QFile::remove(m_snapshotPath);
}

bool Camera::busy() const {
    return m_reader.state() != QProcess::NotRunning || m_photographer.state() != QProcess::NotRunning
           || m_stream.state() != QProcess::NotRunning;
}

void Camera::load() {
    m_enabled = false;
    m_ignore.clear();
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    m_device = json.value("device").toString(m_device);
    m_frameWidth = json.value("width").toInt(m_frameWidth);
    m_frameHeight = json.value("height").toInt(m_frameHeight);
    m_x = json.value("x").toInt();
    m_width = json.value("w").toInt();
    m_yFull = json.value("yFull").toInt();
    m_yEmpty = json.value("yEmpty").toInt();
    for (const auto &range : json.value("ignore").toArray())
        m_ignore.append({range.toArray().at(0).toInt(), range.toArray().at(1).toInt()});
    m_enabled = !m_device.isEmpty() && m_width > 0 && m_x >= 0 && m_x + m_width <= m_frameWidth && m_yFull >= 0
                && m_yEmpty > m_yFull && m_yEmpty < m_frameHeight;
}

QStringList Camera::input() const {
    return {"-loglevel", "error", "-f", "v4l2", "-input_format", "mjpeg", "-video_size",
            QString("%1x%2").arg(m_frameWidth).arg(m_frameHeight), "-i", m_device};
}

// The strip of the tank, as an ffmpeg filter. Gray before the crop, or the
// crop is rounded to the colour format's even sizes.
QString Camera::crop() {
    m_stripTop = std::max(0, m_yFull - Headroom);
    return QString("format=gray,crop=%1:%2:%3:%4").arg(m_width).arg(m_yEmpty - m_stripTop + 1).arg(m_x).arg(m_stripTop);
}

void Camera::read() {
    if (!m_enabled || busy())
        return;
    // The first frames are spent on exposure; the 45th and 90th are settled
    // and about a second and a half apart.
    m_reader.start(m_ffmpeg, input() + QStringList{"-vf", "select='eq(n,45)+eq(n,90)'," + crop(), "-fps_mode",
                                                   "passthrough", "-frames:v", "2", "-f", "rawvideo", "-"});
    m_timeout.start();
}

void Camera::watch() {
    if (!m_enabled || busy())
        return;
    m_buffer.clear();
    m_recent.clear();
    m_stopping = false;
    // The first two pictures are spent on exposure.
    m_warmUp = 2;
    m_stream.start(m_ffmpeg, input() + QStringList{"-vf", "fps=1," + crop(), "-f", "rawvideo", "-"});
    m_stall.start();
}

void Camera::stopWatching() {
    if (m_stream.state() == QProcess::NotRunning)
        return;
    m_stopping = true;
    m_stall.stop();
    m_stream.kill();
    // Gone before the next user of the webcam starts; a killed process takes
    // no time worth leaving the GUI thread for.
    m_stream.waitForFinished(2000);
}

// Rows from the tank's floor up to the water's surface in one picture.
std::optional<double> Camera::surface(const QByteArray &frame) const {
    // Fixed lines are given as rows of the whole picture.
    QList<QPair<int, int>> ignore;
    for (const auto &range : m_ignore)
        ignore.append({range.first - m_stripTop, range.second - m_stripTop});
    const auto level = Waterline::level(frame, m_width, ignore);
    if (!level)
        return std::nullopt;
    const double rows = *level * (m_yEmpty - m_stripTop);
    // The tank's floor, or the jug's foot on the sill when the jug has been
    // moved, is an edge of its own right at the bottom. A line down there
    // can't be told from it, so it is not taken for water.
    if (rows < FloorShare * (m_yEmpty - m_yFull))
        return std::nullopt;
    return rows;
}

void Camera::accept(double rows) {
    const int row = m_yEmpty - qRound(rows);
    if (m_learnFull && row <= m_yFull + LearnBelow && row != m_yFull) {
        m_yFull = row;
        save();
    }
    // Only the reading right after "it's full" may move the mark.
    m_learnFull = false;
    const double level = std::min(1.0, rows / (m_yEmpty - m_yFull));
    if (m_state != Seen || m_percent != qRound(level * 100))
        set(Seen, qRound(level * 100));
    emit levelRead(level);
}

void Camera::streamed() {
    m_buffer += m_stream.readAllStandardOutput();
    const qsizetype frame = qsizetype(m_width) * (m_yEmpty - m_stripTop + 1);
    while (m_buffer.size() >= frame) {
        const QByteArray picture = m_buffer.left(frame);
        m_buffer.remove(0, frame);
        m_stall.start();
        if (m_warmUp > 0) {
            --m_warmUp;
            continue;
        }
        const auto rows = surface(picture);
        m_recent.append(rows ? *rows : -1);
        if (m_recent.size() > 3)
            m_recent.removeFirst();
        if (m_recent.size() < 3)
            continue;
        // Three seconds in agreement: water at rest, not a hand, a pour in
        // progress, or the jug on its way to the tap.
        const auto [low, high] = std::minmax_element(m_recent.begin(), m_recent.end());
        if (*low >= 0 && *high - *low <= 0.02 * (m_yEmpty - m_yFull))
            accept((m_recent[0] + m_recent[1] + m_recent[2]) / 3);
        else if (*high < 0 && m_state != NotSeen)
            set(NotSeen);
    }
}

void Camera::readFinished(int exitCode, QProcess::ExitStatus status) {
    m_timeout.stop();
    const QByteArray frames = m_reader.readAllStandardOutput();
    const qsizetype frame = qsizetype(m_width) * (m_yEmpty - m_stripTop + 1);
    if (status != QProcess::NormalExit || exitCode != 0 || frames.size() != 2 * frame) {
        set(Failed, 0, lastLine(m_reader, m_device));
    } else {
        const auto first = surface(frames.left(frame)), second = surface(frames.mid(frame));
        if (!first || !second || std::abs(*first - *second) > 0.03 * (m_yEmpty - m_yFull)) {
            set(NotSeen);
            m_learnFull = false;
        } else {
            accept((*first + *second) / 2);
        }
    }
    if (m_snapshotWanted)
        takeSnapshot();
}

void Camera::learnFull() {
    if (!m_enabled)
        return;
    m_learnFull = true;
    // While watching, the next settled picture does it.
    read();
}

void Camera::takeSnapshot() {
    // The webcam serves one program at a time.
    stopWatching();
    if (busy()) {
        m_snapshotWanted = true;
        return;
    }
    m_snapshotWanted = false;
    m_snapshot.clear();
    m_snapshotError.clear();
    emit snapshotChanged();
    m_photographer.start(m_ffmpeg, QStringList{"-y"} + input()
                                       + QStringList{"-vf", "select='eq(n,45)'", "-frames:v", "1", "-q:v", "4", m_snapshotPath});
    m_timeout.start();
}

void Camera::snapshotFinished(int exitCode, QProcess::ExitStatus status) {
    m_timeout.stop();
    if (status != QProcess::NormalExit || exitCode != 0 || !QFileInfo::exists(m_snapshotPath)) {
        m_snapshotError = lastLine(m_photographer, m_device);
    } else {
        // The file is the same each time, so the address changes to have the
        // window load the new picture.
        m_snapshot = QUrl::fromLocalFile(m_snapshotPath);
        m_snapshot.setFragment(QString::number(++m_snapshots));
    }
    emit snapshotChanged();
}

bool Camera::calibrate(double x, double y, double width, double height) {
    int left = qRound(x * m_frameWidth), strip = qRound(width * m_frameWidth);
    if (strip > StripWidth) {
        left += (strip - StripWidth) / 2;
        strip = StripWidth;
    }
    const int top = qRound(y * m_frameHeight), bottom = qRound((y + height) * m_frameHeight) - 1;
    // Too small a box has no room for a water line.
    if (left < 0 || strip < 20 || left + strip > m_frameWidth || top < 0 || bottom >= m_frameHeight || bottom - top < 60)
        return false;

    m_x = left;
    m_width = strip;
    m_yFull = top;
    m_yEmpty = bottom;
    // The lines that never moved were for the old spot.
    m_ignore.clear();
    if (!save())
        return false;
    load();
    set(Idle);
    return m_enabled;
}

bool Camera::save() {
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return false;
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    QJsonArray ignore;
    for (const auto &range : m_ignore)
        ignore.append(QJsonArray{range.first, range.second});
    const QJsonObject json{{"device", m_device}, {"width", m_frameWidth}, {"height", m_frameHeight}, {"x", m_x},
                           {"w", m_width},       {"yFull", m_yFull},      {"yEmpty", m_yEmpty},      {"ignore", ignore}};
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(json).toJson()) >= 0 && file.commit();
}

void Camera::set(State state, int percent, const QString &error) {
    m_state = state;
    m_percent = percent;
    m_error = error;
    emit changed();
}
