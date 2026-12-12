#pragma once

#include <QDate>
#include <QList>
#include <QObject>
#include <QString>
#include <functional>

// The jug has no sensor the PC can read, so everything here is an estimate
// worked out from what the user logs: pours, refills, charges, filter changes.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int waterMl READ waterMl NOTIFY changed)
    Q_PROPERTY(int waterPercent READ waterPercent NOTIFY changed)
    Q_PROPERTY(int glassesLeft READ glassesLeft NOTIFY changed)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY changed)
    Q_PROPERTY(int batteryMlLeft READ batteryMlLeft NOTIFY changed)
    Q_PROPERTY(int filterPercent READ filterPercent NOTIFY changed)
    Q_PROPERTY(int filterMlLeft READ filterMlLeft NOTIFY changed)
    Q_PROPERTY(int filterDaysLeft READ filterDaysLeft NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(QString saveError READ saveError NOTIFY changed)
    Q_PROPERTY(int cameraDoubtPercent READ cameraDoubtPercent NOTIFY changed)

public:
    // The ED01W's numbers. The battery figure comes from Waterdrop's "about
    // 30 days at 101 to 135 oz a day" (3 to 4 L), so one charge is taken as
    // thirty full tanks.
    static constexpr int TankMl = 3500;
    static constexpr int GlassMl = 430;
    static constexpr int BatteryMl = 105000;
    static constexpr int FilterMl = 757000;
    static constexpr int FilterDays = 90;
    // A camera reading this far from the estimate is more often a moved jug
    // or lamp than water, so it waits for the user to accept it.
    static constexpr int DoubtMl = 1500;

    // An empty path means the user's own state file; tests pass a temp one,
    // and a clock they control.
    explicit Backend(const QString &statePath = QString(), std::function<QDate()> today = {},
                     QObject *parent = nullptr);

    int waterMl() const { return m_state.waterMl; }
    int waterPercent() const;
    int glassesLeft() const { return m_state.waterMl / GlassMl; }
    int batteryPercent() const;
    int batteryMlLeft() const { return BatteryMl - m_state.batteryUsedMl; }
    int filterPercent() const;
    int filterMlLeft() const { return FilterMl - m_state.filterUsedMl; }
    int filterDaysLeft() const;
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString saveError() const { return m_saveError; }
    // The reading that waits to be accepted, or -1 when none does.
    int cameraDoubtPercent() const { return m_doubtMl < 0 ? -1 : qRound(100.0 * m_doubtMl / TankMl); }

    // Pours what the tank still has when it holds less than asked.
    Q_INVOKABLE void pour(int ml = GlassMl);
    Q_INVOKABLE void refill();
    Q_INVOKABLE void charged();
    Q_INVOKABLE void newFilter();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // The filter's days left move with the calendar, not with any action, so
    // the window asks for this when it comes to the front.
    Q_INVOKABLE void refresh() { emit changed(); }

    // What the camera saw of the tank, 0 to 1. A level close to the estimate
    // changes nothing; a lower one is water that was poured, and a higher one
    // a refill. One far from the estimate changes nothing by itself.
    void cameraSaw(double level);
    // Takes the camera's latest reading as the water level, however far from
    // the estimate it is: the user looked and asked for it.
    Q_INVOKABLE void syncCamera();

signals:
    void changed();
    // The user said the tank is full, which is the camera's chance to learn
    // where full is.
    void refillLogged();

private:
    struct State {
        int waterMl = TankMl;
        int batteryUsedMl = 0;
        int filterUsedMl = 0;
        QDate filterSince;

        bool operator==(const State &other) const {
            return waterMl == other.waterMl && batteryUsedMl == other.batteryUsedMl
                   && filterUsedMl == other.filterUsedMl && filterSince == other.filterSince;
        }
    };

    void apply(const State &next);
    void take(int seenMl);
    void load();
    void save();

    QString m_path;
    std::function<QDate()> m_today;
    State m_state;
    QList<State> m_undo, m_redo;
    QString m_saveError;
    int m_doubtMl = -1;
    int m_seenMl = -1;
};
