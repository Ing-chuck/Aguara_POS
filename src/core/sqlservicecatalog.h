#ifndef SQLSERVICECATALOG_H
#define SQLSERVICECATALOG_H

#include <servicecatalog.h>

#include <QObject>
#include <QSqlDatabase>

class ConnectionMonitor;
class QSqlQuery;
class UserService;

/// ServiceCatalog on the core's database.
class SqlServiceCatalog : public QObject, public ServiceCatalog
{
    Q_OBJECT
    Q_INTERFACES(ServiceCatalog)

public:
    explicit SqlServiceCatalog(ConnectionMonitor *monitor, QObject *parent = nullptr);

    void setUsers(UserService *users) { m_users = users; }

    QList<ServiceInfo> services(bool inactive = false) const override;
    qint64 saveService(const ServiceInfo &service) override;
    bool setServiceActive(qint64 id, bool active) override;
    QStringList categories() const override;
    QString lastError() const override { return m_lastError; }

private:
    QSqlDatabase db() const;
    bool exec(QSqlQuery &q) const;
    bool valid(const ServiceInfo &s) const;
    bool writeFields(qint64 id, const QList<ServiceField> &fields);

    ConnectionMonitor *m_monitor;
    QString m_connectionName;
    UserService *m_users = nullptr;
    mutable QList<ServiceInfo> m_known;         // all of them: what an outage still offers
    mutable QString m_lastError;
    bool m_inTransaction = false;
};

#endif // SQLSERVICECATALOG_H
