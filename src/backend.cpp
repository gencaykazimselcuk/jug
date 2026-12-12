#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cstdlib>

namespace {

// A level never shows 0% while something is left, nor 100% once some is gone.
int percent(qint64 left, qint64 whole) {
    if (left <= 0)
        return 0;
    if (left >= whole)
        return 100;
    return std::clamp(int((left * 100 + whole / 2) / whole), 1, 99);
}

} // namespace

Backend::Backend(const QString &statePath, std::function<QDate()> today, QObject *parent)
    : QObject(parent), m_path(statePath), m_today(std::move(today)) {
    if (m_path.isEmpty())
        m_path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/state.json";
    if (!m_today)
        m_today = [] { return QDate::currentDate(); };
    m_state.filterSince = m_today();
    load();
}

int Backend::waterPercent() const {
    return percent(m_state.waterMl, TankMl);
}

int Backend::batteryPercent() const {
    return percent(batteryMlLeft(), BatteryMl);
}

int Backend::filterDaysLeft() const {
    return std::clamp(FilterDays - int(m_state.filterSince.daysTo(m_today())), 0, int(FilterDays));
}

// The filter is spent by volume or by age, whichever comes first.
int Backend::filterPercent() const {
    return std::min(percent(filterMlLeft(), FilterMl), percent(filterDaysLeft(), FilterDays));
}

void Backend::pour(int ml) {
    const int poured = std::clamp(ml, 0, m_state.waterMl);
    if (poured == 0)
        return;
    State next = m_state;
    next.waterMl -= poured;
    next.batteryUsedMl = std::min(int(BatteryMl), next.batteryUsedMl + poured);
    next.filterUsedMl = std::min(int(FilterMl), next.filterUsedMl + poured);
    apply(next);
}

void Backend::refill() {
    State next = m_state;
    next.waterMl = TankMl;
    apply(next);
    emit refillLogged();
}

void Backend::charged() {
    State next = m_state;
    next.batteryUsedMl = 0;
    apply(next);
}

void Backend::newFilter() {
    State next = m_state;
    next.filterUsedMl = 0;
    next.filterSince = m_today();
    apply(next);
}

void Backend::cameraSaw(double level) {
    const int seen = std::clamp(qRound(level * TankMl / 10) * 10, 0, int(TankMl));
    m_seenMl = seen;
    const int doubt = std::abs(seen - m_state.waterMl) >= DoubtMl ? seen : -1;
    if (doubt != m_doubtMl) {
        m_doubtMl = doubt;
        emit changed();
    }
    // The reading wobbles a little, and each wobble counted as a pour would
    // wear the filter and battery down for nothing.
    if (doubt < 0 && std::abs(seen - m_state.waterMl) >= 100)
        take(seen);
}

void Backend::syncCamera() {
    if (m_seenMl < 0)
        return;
    const bool doubted = m_doubtMl >= 0;
    m_doubtMl = -1;
    if (m_seenMl != m_state.waterMl)
        take(m_seenMl);
    else if (doubted)
        emit changed();
}

void Backend::take(int seenMl) {
    if (seenMl < m_state.waterMl) {
        pour(m_state.waterMl - seenMl);
    } else {
        State next = m_state;
        next.waterMl = seenMl;
        apply(next);
    }
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    m_redo.append(m_state);
    m_state = m_undo.takeLast();
    save();
    emit changed();
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo.append(m_state);
    m_state = m_redo.takeLast();
    save();
    emit changed();
}

void Backend::apply(const State &next) {
    // Refilling a full tank changes nothing, so it leaves nothing to undo.
    if (next == m_state)
        return;
    m_undo.append(m_state);
    if (m_undo.size() > 100)
        m_undo.removeFirst();
    m_redo.clear();
    m_state = next;
    save();
    emit changed();
}

void Backend::load() {
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    // A damaged file gives the values it still has, each kept in range.
    m_state.waterMl = std::clamp(json.value("waterMl").toInt(TankMl), 0, int(TankMl));
    m_state.batteryUsedMl = std::clamp(json.value("batteryUsedMl").toInt(0), 0, int(BatteryMl));
    m_state.filterUsedMl = std::clamp(json.value("filterUsedMl").toInt(0), 0, int(FilterMl));
    const QDate since = QDate::fromString(json.value("filterSince").toString(), Qt::ISODate);
    if (since.isValid())
        m_state.filterSince = since;
}

void Backend::save() {
    QString error;
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath())) {
        error = QFileInfo(m_path).absolutePath();
    } else {
        // Atomic, and never a rewrite in place: a save that can't finish
        // leaves the last good file as it was.
        QSaveFile file(m_path);
        file.setDirectWriteFallback(false);
        const QJsonObject json{{"waterMl", m_state.waterMl},
                               {"batteryUsedMl", m_state.batteryUsedMl},
                               {"filterUsedMl", m_state.filterUsedMl},
                               {"filterSince", m_state.filterSince.toString(Qt::ISODate)}};
        if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(json).toJson()) < 0 || !file.commit())
            error = m_path;
    }
    m_saveError = error;
}
