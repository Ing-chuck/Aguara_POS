#ifndef SQLINVOICESERVICE_H
#define SQLINVOICESERVICE_H

#include <invoiceservice.h>

#include <QObject>
#include <QSqlDatabase>

class ConnectionMonitor;
class QSqlQuery;
class UserService;

/// InvoiceService on the core's database. It remembers the last timbrados it
/// read: a register keeps printing facturas during an outage.
class SqlInvoiceService : public QObject, public InvoiceService
{
    Q_OBJECT
    Q_INTERFACES(InvoiceService)

public:
    explicit SqlInvoiceService(ConnectionMonitor *monitor, QObject *parent = nullptr);

    void setUsers(UserService *users) { m_users = users; }

    QList<Timbrado> timbrados(bool inactive = false) const override;
    qint64 saveTimbrado(const Timbrado &timbrado) override;
    bool setTimbradoActive(qint64 id, bool active) override;
    QList<CashRegister> registers() const override;
    std::optional<Timbrado> currentTimbrado(qint64 registerId, const QDate &day) const override;
    QString lastError() const override { return m_lastError; }

    /// The last known state of one, also inactive: what a printed factura says.
    std::optional<Timbrado> known(qint64 id) const;
    /// The sales service printed `number` with it.
    void noteUsed(qint64 id, qint64 number);

private:
    QSqlDatabase db() const;
    bool exec(QSqlQuery &q) const;

    ConnectionMonitor *m_monitor;
    QString m_connectionName;
    UserService *m_users = nullptr;
    mutable QList<Timbrado> m_known;            // all of them, newest first
    mutable QString m_lastError;
};

#endif // SQLINVOICESERVICE_H
