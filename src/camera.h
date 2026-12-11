#pragma once

#include <QList>
#include <QObject>
#include <QPair>
#include <QProcess>
#include <QString>
#include <QTimer>

// Reads the tank's water level from a webcam pointed at the backlit jug. It
// is on only when a calibration file says where the tank is in the picture.
class Camera : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled CONSTANT)
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    enum State { Idle, Seen, NotSeen, Failed };
    Q_ENUM(State)

    // An empty path means the user's own calibration; tests pass their own,
    // and a stand-in for ffmpeg.
    explicit Camera(const QString &calibrationPath = QString(), const QString &ffmpeg = "ffmpeg",
                    QObject *parent = nullptr);
    ~Camera() override;

    bool enabled() const { return m_enabled; }
    State state() const { return m_state; }
    int percent() const { return m_percent; }
    QString error() const { return m_error; }

    // Takes two pictures a moment apart; a level counts only when both agree,
    // so a hand or a jug in motion is never read as water.
    Q_INVOKABLE void read();

signals:
    void changed();
    void levelRead(double level);

private:
    void finished(int exitCode, QProcess::ExitStatus status);
    void set(State state, int percent = 0, const QString &error = QString());

    bool m_enabled = false;
    QString m_ffmpeg, m_device;
    int m_frameWidth = 0, m_frameHeight = 0, m_x = 0, m_width = 0, m_yFull = 0, m_yEmpty = 0;
    QList<QPair<int, int>> m_ignore;
    QProcess m_process;
    QTimer m_timeout;
    State m_state = Idle;
    int m_percent = 0;
    QString m_error;
};
