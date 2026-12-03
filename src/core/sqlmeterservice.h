#ifndef SQLMETERSERVICE_H
#define SQLMETERSERVICE_H

#include <meterservice.h>

#include <QObject>
#include <QSqlDatabase>
#include <QVariant>

class ConnectionMonitor;
class QSqlQuery;
class UserService;

/// MeterService on the core's database.
class SqlMeterService : public QObject, public MeterService
{
    Q_OBJECT
    Q_INTERFACES(MeterService)

public:
    explicit SqlMeterService(ConnectionMonitor *monitor, QObject *parent = nullptr);

    void setUsers(UserService *users) { m_users = users; }

    QList<Meter> meters(bool inactive = false) const override;
    qint64 saveMeter(const Meter &meter) override;
    bool setMeterActive(qint64 id, bool active) override;
    std::optional<MeterCheck> addReading(qint64 meterId, qint64 value, qint64 own, qint64 sessionId,
                                         const QString &note) override;
    QList<MeterCheck> checks(const QDate &from, const QDate &to, qint64 meterId = 0) const override;
    QList<MeterCheck> sessionChecks(qint64 sessionId) const override;
    QString lastError() const override { return m_lastError; }

private:
    struct Reading {
        qint64    id = 0;
        qint64    meterId = 0;
        QString   meter;
        QDateTime when;
        qint64    value = 0;
        qint64    own = 0;
        qint64    sessionId = 0;
        QString   user;
        QString   note;
    };

    QSqlDatabase db() const;
    bool exec(QSqlQuery &q) const;
    QVariant timeValue(const QDateTime &when) const;
    /// Every reading, of one meter or all, by meter and in order.
    QList<Reading> readings(qint64 meterId) const;
    /// `current` against `previous`; with no previous, start == end.
    MeterCheck check(const Reading &current, const Reading *previous) const;
    /// Units of the meter's articles sold in (from, to], less returns.
    qint64 sold(qint64 meterId, const QDateTime &from, const QDateTime &to) const;

    ConnectionMonitor *m_monitor;
    QString m_connectionName;
    UserService *m_users = nullptr;
    mutable QString m_lastError;
    bool m_inTransaction = false;
};

#endif // SQLMETERSERVICE_H
