#include "camera.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <cmath>

#include "waterline.h"

Camera::Camera(const QString &calibrationPath, const QString &ffmpeg, QObject *parent)
    : QObject(parent), m_ffmpeg(ffmpeg) {
    QFile file(calibrationPath.isEmpty()
                   ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/camera.json"
                   : calibrationPath);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        m_device = json.value("device").toString();
        m_frameWidth = json.value("width").toInt();
        m_frameHeight = json.value("height").toInt();
        m_x = json.value("x").toInt();
        m_width = json.value("w").toInt();
        m_yFull = json.value("yFull").toInt();
        m_yEmpty = json.value("yEmpty").toInt();
        // Rows are given as they are in the whole picture; the strip starts at
        // the full mark.
        for (const auto &range : json.value("ignore").toArray())
            m_ignore.append({range.toArray().at(0).toInt() - m_yFull, range.toArray().at(1).toInt() - m_yFull});
        m_enabled = !m_device.isEmpty() && m_width > 0 && m_x >= 0 && m_x + m_width <= m_frameWidth && m_yFull >= 0
                    && m_yEmpty > m_yFull && m_yEmpty < m_frameHeight;
    }

    // A camera that never answers must not leave the reading stuck.
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(20000);
    connect(&m_timeout, &QTimer::timeout, &m_process, &QProcess::kill);
    connect(&m_process, &QProcess::finished, this, &Camera::finished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            set(Failed, 0, m_ffmpeg);
        }
    });
}

Camera::~Camera() {
    m_process.disconnect(this);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
}

void Camera::read() {
    if (!m_enabled || m_process.state() != QProcess::NotRunning)
        return;
    const int height = m_yEmpty - m_yFull + 1;
    // The first frames are spent on exposure; the 45th and 90th are settled
    // and about a second and a half apart. Gray before the crop, or the crop
    // is rounded to the colour format's even sizes.
    const QString filter = QString("select='eq(n,45)+eq(n,90)',format=gray,crop=%1:%2:%3:%4")
                               .arg(m_width).arg(height).arg(m_x).arg(m_yFull);
    m_process.start(m_ffmpeg, {"-loglevel", "error", "-f", "v4l2", "-input_format", "mjpeg", "-video_size",
                               QString("%1x%2").arg(m_frameWidth).arg(m_frameHeight), "-i", m_device, "-vf", filter,
                               "-fps_mode", "passthrough", "-frames:v", "2", "-f", "rawvideo", "-"});
    m_timeout.start();
}

void Camera::finished(int exitCode, QProcess::ExitStatus status) {
    m_timeout.stop();
    const QByteArray frames = m_process.readAllStandardOutput();
    const qsizetype frame = qsizetype(m_width) * (m_yEmpty - m_yFull + 1);
    if (status != QProcess::NormalExit || exitCode != 0 || frames.size() != 2 * frame) {
        // ffmpeg's last line names the trouble: no such device, device busy.
        const QString said = QString::fromUtf8(m_process.readAllStandardError()).trimmed();
        set(Failed, 0, said.isEmpty() ? m_device : said.section('\n', -1));
        return;
    }
    const auto first = Waterline::level(frames.left(frame), m_width, m_ignore);
    const auto second = Waterline::level(frames.mid(frame), m_width, m_ignore);
    if (!first || !second || std::abs(*first - *second) > 0.03) {
        set(NotSeen);
        return;
    }
    const double level = (*first + *second) / 2;
    set(Seen, qRound(level * 100));
    emit levelRead(level);
}

void Camera::set(State state, int percent, const QString &error) {
    m_state = state;
    m_percent = percent;
    m_error = error;
    emit changed();
}
