#pragma once

#include <QList>
#include <QObject>
#include <QPair>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <optional>

// Reads the tank's water level from a webcam pointed at the backlit jug. It
// reads only once a calibration file says where the tank is in the picture.
class Camera : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QUrl snapshot READ snapshot NOTIFY snapshotChanged)
    Q_PROPERTY(QString snapshotError READ snapshotError NOTIFY snapshotChanged)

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
    QUrl snapshot() const { return m_snapshot; }
    QString snapshotError() const { return m_snapshotError; }

    // Takes two pictures a moment apart; a level counts only when both agree,
    // so a hand or a jug in motion is never read as water.
    Q_INVOKABLE void read();
    // Keeps the camera open and reads a picture every second, so the level
    // follows the jug as it is poured. The webcam serves one program at a
    // time, so nothing else can use it meanwhile. Does nothing when already
    // watching.
    Q_INVOKABLE void watch();
    Q_INVOKABLE void stopWatching();
    // Takes one whole picture for the user to mark the tank on.
    Q_INVOKABLE void takeSnapshot();
    // Where the tank is, as fractions of the picture: the box's top is the
    // full mark and its bottom the tank's floor.
    Q_INVOKABLE bool calibrate(double x, double y, double width, double height);
    // The user says the tank is full right now: the next reading that sees
    // the surface moves the full mark to it. This is how the calibration
    // keeps up as the jug and camera drift.
    Q_INVOKABLE void learnFull();

signals:
    void changed();
    void snapshotChanged();
    void levelRead(double level);

private:
    void load();
    QStringList input() const;
    QString crop();
    std::optional<double> surface(const QByteArray &frame) const;
    void accept(double rows);
    void streamed();
    bool save();
    void readFinished(int exitCode, QProcess::ExitStatus status);
    void snapshotFinished(int exitCode, QProcess::ExitStatus status);
    void set(State state, int percent = 0, const QString &error = QString());
    bool busy() const;

    QString m_path, m_ffmpeg, m_snapshotPath;
    bool m_enabled = false;
    QString m_device = "/dev/video0";
    int m_frameWidth = 1920, m_frameHeight = 1080, m_x = 0, m_width = 0, m_yFull = 0, m_yEmpty = 0;
    QList<QPair<int, int>> m_ignore;
    QProcess m_reader, m_photographer, m_stream;
    QTimer m_timeout, m_stall;
    QByteArray m_buffer;
    QList<double> m_recent;
    int m_warmUp = 0;
    bool m_stopping = false;
    bool m_snapshotWanted = false, m_learnFull = false;
    int m_stripTop = 0;
    int m_snapshots = 0;
    State m_state = Idle;
    int m_percent = 0;
    QString m_error, m_snapshotError;
    QUrl m_snapshot;
};
