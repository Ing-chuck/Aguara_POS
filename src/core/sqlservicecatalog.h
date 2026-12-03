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
    QList<ProviderAccount> accounts(bool inactive = false) const override;
    qint64 saveAccount(const ProviderAccount &account) override;
    bool setAccountActive(qint64 id, bool active) override;
    QList<ProviderMovement> accountMovements(qint64 id, const QDate &from, const QDate &to) const override;
    bool addAccountMovement(qint64 id, const char *type, Money amount, Money paid, const QString &note) override;
    bool checkAccount(qint64 id, Money reported, qint64 sessionId) override;
    QList<BalanceCheck> sessionChecks(qint64 sessionId) const override;
    QString lastError() const override { return m_lastError; }

private:
    QSqlDatabase db() const;
    bool exec(QSqlQuery &q) const;
    bool valid(const ServiceInfo &s) const;
    bool writeFields(qint64 id, const QList<ServiceField> &fields);
    bool begin();
    bool commit();
    void rollback();
    QVariant timeValue(const QDateTime &when) const;

    ConnectionMonitor *m_monitor;
    QString m_connectionName;
    UserService *m_users = nullptr;
    mutable QList<ServiceInfo> m_known;         // all of them: what an outage still offers
    mutable QList<ProviderAccount> m_knownAccounts;
    mutable QString m_lastError;
    bool m_inTransaction = false;
};

#endif // SQLSERVICECATALOG_H
