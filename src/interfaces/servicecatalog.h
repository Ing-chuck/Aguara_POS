#ifndef SERVICECATALOG_H
#define SERVICECATALOG_H

#include "apiversion.h"
#include "aguara_global.h"
#include "money.h"
#include "salesservice.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QtPlugin>

#include <optional>

/// What a service asks the cashier for, and how it is checked.
namespace ServiceFieldType {
constexpr const char *Text     = "texto";
constexpr const char *Number   = "numero";      ///< digits only: NIS, contract, account
constexpr const char *Phone    = "telefono";    ///< a Paraguayan mobile: 09xx xxx xxx
constexpr const char *Document = "documento";   ///< cédula or RUC: digits, maybe -DV
}

struct ServiceField {
    QString name;                   ///< "Teléfono", "NIS", "Nro. de contrato"
    QString type = QString::fromLatin1(ServiceFieldType::Text);
    bool    required = true;
    int     minLength = 0;          ///< of what is typed, 0: any
    int     maxLength = 0;          ///< 0: any
    bool    confirm = false;        ///< typed twice: a wrong phone loses the top-up
};

/// A kind of service the store offers, as it is set up in Servicios. Rates are
/// in thousandths of a percent: 1,5 % is 1500. A fee and a commission can each
/// have a fixed part and a percent, and add up.
struct ServiceInfo {
    qint64  id = 0;
    QString name;                   ///< "Recarga Tigo", "ANDE", "Giro Tigo recibido"
    QString category;               ///< the first choice at the till: "Recargas"...
    bool    payout = false;         ///< the store hands the amount to the customer
    /// A cash withdrawal with a card: the card pays the amount, the store
    /// hands it in cash. Not `payout`: no provider's money is involved.
    bool    withdrawal = false;
    /// The provider's balance (an account()) its operations move. 0: none.
    qint64  accountId = 0;
    Money   minAmount = 0;          ///< 0: any
    Money   maxAmount = 0;          ///< 0: any
    QList<Money> presetAmounts;     ///< offered at the till, one key each
    Money   feeFixed = 0;           ///< charged to the customer
    int     feeRate = 0;
    bool    feeEditable = false;    ///< the cashier may change it: fees by bands
    int     feeVatRate = 10;        ///< 10, 5 or 0
    Money   commissionFixed = 0;    ///< what the provider pays the store
    int     commissionRate = 0;
    QList<ServiceField> fields;
    bool    active = true;
};

/// What a provider owes the store, by service: to check against its statement.
struct ServiceTotal {
    QString    name;
    QString    category;
    int        count = 0;
    Money      collected = 0;       ///< from customers, for the provider
    Money      paidOut = 0;         ///< to customers, from the provider
    Money      fees = 0;            ///< the store's, charged on the tickets
    MilliMoney commission = 0;
    Money      withdrawn = 0;       ///< cash handed over for cards
};

namespace ProviderMovementType {
constexpr const char *Sale       = "venta";        ///< a sale's service
constexpr const char *Void       = "anulacion";    ///< that sale voided
constexpr const char *Payment    = "pago";         ///< balance bought, or what was owed paid
constexpr const char *Commission = "comision";     ///< credited by the provider into the balance
constexpr const char *Adjustment = "ajuste";       ///< to what the provider says, or the opening balance
}

/// A provider's line or account that has a balance: the phone that sells
/// top-ups, the wallet, the collection network's account. What the store has
/// there: services use it, payments add to it. Below zero, the store owes it
/// (a network that collects first and is paid later).
struct ProviderAccount {
    qint64    id = 0;
    QString   name;                 ///< "Tigo 1 - 0983 338017"
    QString   provider;             ///< "Tigo", for the reports
    qint64    registerId = 0;       ///< the register that checks it at closing; 0: none
    QString   registerName;
    Money     minimum = 0;          ///< below this, the till warns: buy more. 0: no warning
    Money     balance = 0;          ///< read only: it moves with its movements
    QString   notes;                ///< how to load it, whom to call. Never a PIN or a password
    bool      active = true;
    QDateTime lastCheck;            ///< invalid: never checked
    Money     lastDifference = 0;   ///< of the last check: what it said - the system

    bool low() const { return active && minimum > 0 && balance < minimum; }
};

struct ProviderMovement {
    qint64    id = 0;
    QDateTime when;
    QString   type;                 ///< ProviderMovementType
    Money     amount = 0;           ///< + into the balance, - out of it
    Money     balance = 0;          ///< after it
    Money     paid = 0;             ///< a payment: what it cost the store
    QString   document;             ///< "Venta 001-000123", "Caja 1"
    QString   user;
    QString   note;
};

/// What a line said, against what the system expected then.
struct BalanceCheck {
    qint64    accountId = 0;
    QString   account;
    QDateTime when;
    Money     system = 0;
    Money     reported = 0;
    QString   user;

    Money difference() const { return reported - system; }
};

namespace AguaraService {

/// 100 %, in the thousandths of a percent the rates are kept in.
constexpr int FullRate = 100000;

/// The fixed part and the percent, rounded to the guaraní: it is paid now.
AGUARA_EXPORT Money fee(const ServiceInfo &service, Money amount);
/// The fixed part and the percent, exact to the thousandth of a guaraní.
AGUARA_EXPORT MilliMoney commission(const ServiceInfo &service, Money amount);

/// "1,5 %". And back: "1,5", "1.5" or "1,5 %" is 1500; up to three decimals.
AGUARA_EXPORT QString formatRate(int rate);
AGUARA_EXPORT bool parseRate(const QString &text, int *rate);

/// "Gs. 1.000 + 1,5 %", "Sin cargo".
AGUARA_EXPORT QString describeFee(const ServiceInfo &service);
AGUARA_EXPORT QString describeCommission(const ServiceInfo &service);

/// As it is kept: a phone or a number without its spaces and dashes, a
/// document in capitals. The rest trimmed.
AGUARA_EXPORT QString normalize(const ServiceField &field, const QString &value);
/// Why the value doesn't do, in Spanish. Empty if it does. Pass it normalized.
AGUARA_EXPORT QString checkField(const ServiceField &field, const QString &value);
/// Why the amount doesn't do. Empty if it does.
AGUARA_EXPORT QString checkAmount(const ServiceInfo &service, Money amount);

/// "Recarga Tigo 0981123456": the name and what tells it apart, for the
/// sale's screen and the ticket.
AGUARA_EXPORT QString lineDescription(const ServiceCharge &charge);
/// "Teléfono: 0981123456, NIS: 12345"
AGUARA_EXPORT QString dataText(const QList<ServiceDatum> &data);

/// The service as it goes on a sale. `fee` is what was charged: the cashier
/// may have changed it (feeEditable).
AGUARA_EXPORT ServiceCharge charge(const ServiceInfo &service, Money amount, Money fee,
                                   const QList<ServiceDatum> &data);

} // namespace AguaraService

/// The services the store offers: top-ups, bills, giros. Provided by the core;
/// the till sells them, the Servicios module sets them up. Every method returns
/// false, 0 or nothing on failure, with the reason in lastError().
class ServiceCatalog {
public:
    virtual ~ServiceCatalog() = default;

    /// By category and name. Without `inactive`, those in use. Without a
    /// connection, the last ones known.
    virtual QList<ServiceInfo> services(bool inactive = false) const = 0;
    /// New (id 0) or changed. Past sales keep what they were charged. Check
    /// servicios.editar first. Returns the id.
    virtual qint64 saveService(const ServiceInfo &service) = 0;
    /// Stops offering it, or offers it again. Past sales stay as they are.
    virtual bool setServiceActive(qint64 id, bool active) = 0;

    /// The categories in use, for the form: those of the services, sorted.
    virtual QStringList categories() const = 0;

    // --- the providers' balances ----------------------------------------

    /// By name. Without `inactive`, those in use. Without a connection, the
    /// last ones known.
    virtual QList<ProviderAccount> accounts(bool inactive = false) const = 0;
    /// New (id 0) or changed; the balance isn't changed here. A new one's
    /// `balance` is its opening balance. Check servicios.editar first.
    virtual qint64 saveAccount(const ProviderAccount &account) = 0;
    virtual bool setAccountActive(qint64 id, bool active) = 0;
    /// Oldest first, between two dates (invalid: no limit).
    virtual QList<ProviderMovement> accountMovements(qint64 id, const QDate &from, const QDate &to) const = 0;
    /// Outside the till: a payment from the bank (Payment: `amount` credited,
    /// `paid` what it cost), a commission credited into it (Commission), or a
    /// correction (Adjustment, + or -). A reason is required for an
    /// adjustment. Check servicios.saldos first.
    virtual bool addAccountMovement(qint64 id, const char *type, Money amount, Money paid, const QString &note) = 0;
    /// What the line or the provider's system says now. `sessionId`: the
    /// closing it was checked at, or 0. Nothing changes: a difference is
    /// recorded, and someone decides on an adjustment.
    virtual bool checkAccount(qint64 id, Money reported, qint64 sessionId) = 0;
    /// The checks recorded at a closing.
    virtual QList<BalanceCheck> sessionChecks(qint64 sessionId) const = 0;

    /// Why the last call failed, in Spanish for the user.
    virtual QString lastError() const = 0;
};

#define ServiceCatalog_iid "org.AguaraPOS.ServiceCatalog/" AGUARA_API_VERSION
Q_DECLARE_INTERFACE(ServiceCatalog, ServiceCatalog_iid)

#endif // SERVICECATALOG_H
