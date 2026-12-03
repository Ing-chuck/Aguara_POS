#ifndef CUSTOMERSERVICE_H
#define CUSTOMERSERVICE_H

#include "apiversion.h"
#include "aguara_global.h"
#include "money.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QtPlugin>

#include <optional>

namespace DocumentType {
constexpr const char *None = "";
constexpr const char *Ruc  = "ruc";     ///< "80009735-1": the part after the hyphen is the check digit
constexpr const char *Ci   = "ci";      ///< identity card: digits only
}

struct Customer {
    qint64  id = 0;
    QString name;
    QString documentType;   ///< DocumentType
    QString document;
    QString address;
    QString phone;
    QString email;
    bool    active = true;
    // The account: read only here, saveCustomer() leaves it alone. See setCredit().
    bool    credit = false;         ///< may buy on account (fiado)
    Money   creditLimit = 0;        ///< what the balance can reach
    Money   balance = 0;            ///< > 0: owes the store; < 0: a deposit, in their favor
};

namespace CustomerMovementType {
constexpr const char *Sale       = "venta";        ///< bought on account
constexpr const char *Payment    = "pago";         ///< paid, or left a deposit
constexpr const char *Void       = "anulacion";    ///< a sale on account voided
constexpr const char *Return     = "devolucion";   ///< goods back from a sale on account
constexpr const char *Adjustment = "ajuste";       ///< an opening balance, a correction
}

/// A line of a customer's statement.
struct CustomerMovement {
    qint64    id = 0;
    QDateTime when;
    QString   type;                 ///< CustomerMovementType
    Money     amount = 0;           ///< + the customer owes more, - less
    Money     balance = 0;          ///< after it
    QString   document;             ///< "Venta 001-000123", "Caja 1"
    QString   user;
    QString   note;
};

namespace AguaraCustomer {

/// The RUC's check digit: modulo 11, as the tax office (SET) defines it. A
/// letter in an old RUC counts as its ASCII code.
AGUARA_EXPORT int rucCheckDigit(const QString &base);
/// "80009735-1": base, hyphen, and the right check digit.
AGUARA_EXPORT bool validRuc(const QString &ruc);
AGUARA_EXPORT bool validCi(const QString &ci);

/// What the customer can still buy on account: up to the limit, plus a
/// deposit in their favor. Without credit, only the deposit.
inline Money available(const Customer &c)
{
    return (c.credit ? c.creditLimit : 0) - c.balance;
}

} // namespace AguaraCustomer

/// The customers. Provided by the core. A sale without a customer is for the
/// final consumer. Every method returns false, 0 or an empty result on
/// failure, with the reason in lastError().
class CustomerService {
public:
    virtual ~CustomerService() = default;

    /// By name or document, active ones unless `inactive`, by name.
    virtual QList<Customer> customers(const QString &filter = QString(), bool inactive = false) const = 0;
    virtual std::optional<Customer> customer(qint64 id) const = 0;
    /// Every customer, without the limit of a search, also the ones who left.
    virtual std::optional<QList<Customer>> allCustomers() const = 0;

    /// New if id == 0. Checks the document. Returns the id. Check clientes.editar first.
    virtual qint64 saveCustomer(const Customer &customer) = 0;
    /// Customers are never deleted: past sales point to them.
    virtual bool setCustomerActive(qint64 id, bool active) = 0;
    /// Saves them all or none, as saveCustomer() would: id == 0 is a new one.
    virtual bool importCustomers(const QList<Customer> &customers, int *saved = nullptr) = 0;

    /// Lets the customer buy on account up to `limit` (> 0), or stops it. The
    /// balance stays. Check clientes.credito first.
    virtual bool setCredit(qint64 id, bool credit, Money limit) = 0;
    /// The statement, oldest first, between two dates (invalid: no limit).
    virtual QList<CustomerMovement> accountMovements(qint64 id, const QDate &from, const QDate &to) const = 0;
    /// An opening balance or a correction: + the customer owes more. A reason
    /// is required. Check clientes.credito first.
    virtual bool adjustAccount(qint64 id, Money amount, const QString &reason) = 0;

    virtual QString lastError() const = 0;
};

#define CustomerService_iid "org.AguaraPOS.CustomerService/" AGUARA_API_VERSION
Q_DECLARE_INTERFACE(CustomerService, CustomerService_iid)

#endif // CUSTOMERSERVICE_H
