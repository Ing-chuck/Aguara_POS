#ifndef CASHSERVICE_H
#define CASHSERVICE_H

#include "apiversion.h"
#include "meterservice.h"
#include "money.h"
#include "servicecatalog.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QVector>
#include <QtPlugin>

#include <optional>

namespace CashMovementType {
constexpr const char *In         = "ingreso";
constexpr const char *Out        = "egreso";       ///< payments to suppliers, expenses: with a category
constexpr const char *Withdrawal = "retiro";       ///< cash taken to the safe
/// Cash handed to another register, and the same cash arriving there: always
/// in pairs, written together (CashService::transfer()).
constexpr const char *TransferOut = "transferencia_salida";
constexpr const char *TransferIn  = "transferencia_entrada";
/// A customer pays their account or leaves a deposit: in cash, or by a card or
/// a transfer, which then waits to be reconciled like a sale's.
constexpr const char *AccountPayment = "cobro_cuenta";
/// Cash paid to a provider: balance bought for a line, or what the store
/// collected for it. It goes into the provider's balance.
constexpr const char *ProviderPayment = "pago_proveedor";
}

/// How many of one note or coin.
struct DenominationCount {
    Money denomination = 0;
    int   count = 0;
};
using CashCount = QList<DenominationCount>;

namespace AguaraCash {

/// Notes and coins in circulation, largest first.
inline QVector<Money> denominations()
{
    return { 100000, 50000, 20000, 10000, 5000, 2000, 1000, 500, 100, 50 };
}

inline Money countTotal(const CashCount &count)
{
    Money total = 0;
    for (const DenominationCount &d : count)
        total += d.denomination * d.count;
    return total;
}

/// Money that comes into the register.
inline bool isIncoming(const QString &type)
{
    return type == QLatin1String(CashMovementType::In) || type == QLatin1String(CashMovementType::TransferIn)
        || type == QLatin1String(CashMovementType::AccountPayment);
}

/// "Retiro", "Transferencia recibida"...
AGUARA_EXPORT QString movementName(const QString &type);

/// The expense category that isn't an expense: what the owner takes is profit
/// leaving, not a cost.
AGUARA_EXPORT QString ownerCategory();

} // namespace AguaraCash

/// A till. Each computer is one register: it is created the first time the
/// computer needs it.
struct CashRegister {
    qint64  id = 0;
    QString name;
    QString station;
};

struct CashSession {
    qint64    id = 0;
    qint64    registerId = 0;
    QString   registerName;
    QDateTime opened;
    QString   openedBy;
    Money     openingFloat = 0;
    bool      open = true;
    QDateTime closed;
    QString   closedBy;
    Money     expected = 0;
    Money     counted = 0;
    Money     difference = 0;       ///< counted - expected
    QString   differenceReason;
    QString   authorizedBy;

    /// Forgotten from another day: only a supervisor may close it.
    bool isStale() const { return open && opened.date() < QDate::currentDate(); }
};

struct CashMovement {
    qint64    id = 0;
    QDateTime when;
    QString   type;                 ///< CashMovementType
    Money     amount = 0;           ///< always positive
    QString   reason;
    QString   user;
    QString   category;             ///< of an expense (egreso)
    /// Only an account payment can come by something else than cash: then it
    /// isn't in the drawer, and waits to be reconciled.
    QString   method = QString::fromLatin1("efectivo");
    QString   reference;
    qint64    customerId = 0;       ///< an account payment's
    QString   customerName;
    qint64    accountId = 0;        ///< a provider payment's
    QString   accountName;
    QString   counterpart;          ///< a transfer's other register

    bool inCash() const { return method == QLatin1String("efectivo"); }
    /// What it does to the drawer: + in, - out, 0 if not in cash.
    Money cashEffect() const { return !inCash() ? 0 : AguaraCash::isIncoming(type) ? amount : -amount; }
    /// "Egreso (Alquiler)", "Transferencia a Caja 2"...
    AGUARA_EXPORT QString describe() const;
};

/// How expenses are grouped, for the profit report.
struct ExpenseCategory {
    qint64  id = 0;
    QString name;
    bool    active = true;
};

/// Money received with one payment method, net of change.
struct PaymentTotal {
    QString method;
    Money   amount = 0;
};

/// A card or transfer of the session, to check against the terminal's batch or
/// the bank's statement.
struct PaymentVoucher {
    QString saleNumber;
    QString method;
    QString reference;
    Money   amount = 0;
};

/// A return in this session.
struct SessionReturn {
    QString number;                 ///< "D-000012"
    QString saleNumber;
    QString method;
    QString reference;
    Money   amount = 0;             ///< what was given back
    QString reason;
    QString user;
    QString authorizedBy;
};

/// Everything the closing sheet shows.
struct CashSessionReport {
    CashSession session;
    int   salesCount = 0;
    Money salesTotal = 0;           ///< without the services' money: their fees, yes
    Money discounts = 0;
    Money rounding = 0;
    int   voidedCount = 0;
    Money voidedTotal = 0;
    Money taxed10 = 0;
    Money vat10 = 0;
    Money taxed5 = 0;
    Money vat5 = 0;
    Money exempt = 0;
    QList<PaymentTotal> payments;
    QList<PaymentVoucher> vouchers;
    QList<SessionReturn> returns;
    /// Services of the session's sales, by name. Their money is not in
    /// salesTotal: it is someone else's, and it is in the payments.
    QList<ServiceTotal> services;
    Money cashRefunds = 0;
    QList<CashMovement> movements;
    Money cashIn = 0;               ///< movements in cash
    Money cashOut = 0;              ///< expenses, withdrawals, transfers and provider payments
    /// Cash handed over for cards (SaleTotals::withdrawals): part of the
    /// payments' change, so already in expectedCash.
    Money withdrawals = 0;
    Money expectedCash = 0;
    CashCount openingCount;
    CashCount closingCount;
    /// What the register's lines said at closing, against the system.
    QList<BalanceCheck> balanceChecks;
    /// The register's counters at closing: copies made, sold and the difference.
    QList<MeterCheck> meterChecks;
};

enum class CloseResult {
    Closed,         ///< the count matched
    Mismatch,       ///< it didn't: count again, or a supervisor closes with the difference
    Failed          ///< see lastError()
};

/// Registers, sessions, cash movements and closing. Provided by the core.
/// The screens must not show the expected amount to whoever is counting: the
/// count at closing is blind.
class CashService {
public:
    virtual ~CashService() = default;

    /// This computer's register. Created the first time.
    virtual CashRegister currentRegister() = 0;
    virtual bool renameRegister(const QString &name) = 0;

    /// The open session of this register, if any, even from another day: an
    /// interrupted session is simply found again after a restart.
    virtual std::optional<CashSession> currentSession() = 0;

    /// `count` is the opening float. Returns false if a session is open.
    virtual bool openSession(const CashCount &count) = 0;

    /// In, Out or Withdrawal, amount > 0, reason required. An expense (Out)
    /// takes one of expenseCategories(). Check caja.movimientos first.
    virtual bool addMovement(const char *type, Money amount, const QString &reason,
                             const QString &category = QString()) = 0;
    virtual QList<CashMovement> movements(qint64 sessionId) const = 0;

    /// The other registers with an open session: where cash can go.
    virtual QList<CashRegister> openRegisters() const = 0;
    /// Cash from this register's session to the open session of another,
    /// both sides at once. Check caja.transferir first.
    virtual bool transfer(qint64 toRegisterId, Money amount, const QString &reason) = 0;

    /// Cash paid from the drawer to a provider: `credited` goes into its
    /// balance, and may be more than `paid` (balance bought at a discount).
    /// Check caja.pago_proveedor first.
    virtual bool payProvider(qint64 accountId, Money paid, Money credited, const QString &note) = 0;
    /// A customer pays their account, or leaves a deposit: `method` is cash or
    /// one of SalesService::paymentMethods(), with its code if it needs one.
    /// Returns the movement's id. Check caja.cobrar_cuenta first.
    virtual qint64 receiveAccountPayment(qint64 customerId, const QString &method, Money amount,
                                         const QString &reference, const QString &note) = 0;

    /// By name. Without `inactive`, those in use.
    virtual QList<ExpenseCategory> expenseCategories(bool inactive = false) const = 0;
    /// New (id 0) or changed. Check caja.categorias first.
    virtual bool saveExpenseCategory(const ExpenseCategory &category) = 0;

    /// Close if `count` matches the expected cash to the guaraní. A failed
    /// count is recorded in the audit log.
    virtual CloseResult closeSession(const CashCount &count) = 0;
    /// Close with a difference: after UserService::authorize() of
    /// caja.cerrar_diferencia. `reason` is required; the difference stays on
    /// the session and in the reports.
    virtual bool closeWithDifference(const CashCount &count, const QString &reason, const QString &authorizedBy) = 0;

    /// Newest first, of every register.
    virtual QList<CashSession> sessions(int limit = 200) const = 0;
    virtual std::optional<CashSessionReport> sessionReport(qint64 sessionId) const = 0;

    /// Why the last call failed, in Spanish for the user.
    virtual QString lastError() const = 0;
};

#define CashService_iid "org.AguaraPOS.CashService/" AGUARA_API_VERSION
Q_DECLARE_INTERFACE(CashService, CashService_iid)

#endif // CASHSERVICE_H
