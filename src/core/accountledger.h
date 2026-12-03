#ifndef ACCOUNTLEDGER_H
#define ACCOUNTLEDGER_H

#include <money.h>

#include <QString>

class ConnectionMonitor;
class QSqlQuery;
class UserService;

/*
    The one place that changes a balance kept as a ledger: a provider's
    (proveedor_cuentas.saldo) and a customer's (clientes.saldo).

    Like the stock, a movement and the new balance are written together inside
    the caller's transaction, so a balance is always the sum of its movements.
    The UPDATE takes the row lock: two registers selling top-ups from the same
    line get consecutive balances.
*/
/// What a ledger movement belongs to. 0: nothing.
struct LedgerLinks {
    qint64 saleId = 0;
    qint64 returnId = 0;
    qint64 cashMovementId = 0;
};

class AccountLedger
{
public:
    using Links = LedgerLinks;

    /// `users` may be null: the records then carry no user name.
    AccountLedger(ConnectionMonitor *monitor, QString connectionName, QString *error, UserService *users)
        : m_monitor(monitor), m_connectionName(std::move(connectionName)), m_error(error), m_users(users) {}

    /// ProviderMovementType. `amount` + into the balance; `paid`, what a
    /// payment cost the store.
    bool provider(qint64 accountId, const char *type, Money amount, Money paid, const QString &note,
                  const LedgerLinks &links = LedgerLinks());
    /// CustomerMovementType. `amount` + the customer owes more.
    bool customer(qint64 customerId, const char *type, Money amount, const QString &note,
                  const LedgerLinks &links = LedgerLinks());

private:
    bool run(QSqlQuery &query);
    /// The new balance, or false.
    bool add(const char *table, qint64 id, Money amount, Money *balance);
    QString userName() const;

    ConnectionMonitor *m_monitor;
    QString m_connectionName;
    QString *m_error;
    UserService *m_users;
};

#endif // ACCOUNTLEDGER_H
