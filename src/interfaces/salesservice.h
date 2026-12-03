#ifndef SALESSERVICE_H
#define SALESSERVICE_H

#include "apiversion.h"
#include "aguara_global.h"
#include "money.h"
#include "quantity.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QtPlugin>

#include <optional>

namespace PaymentMethod {
constexpr const char *Cash     = "efectivo";
// Charged outside the program, on a machine or in a bank it doesn't talk to:
// the code on the voucher is what proves the payment.
constexpr const char *Debit    = "tarjeta_debito";
constexpr const char *Credit   = "tarjeta_credito";
constexpr const char *Transfer = "transferencia";
constexpr const char *Qr       = "qr";
/// Store credit from a return (ReturnService): its code is the note's number.
constexpr const char *CreditNote = "nota_credito";
/// The sale goes on the customer's account (CustomerService): up to what the
/// customer has available. Needs the sale's customer and a connection.
constexpr const char *Account    = "cuenta_corriente";
}

/// A way of paying besides cash, which is always there. All of them are
/// reconciled apart: only cash is counted in the drawer. The store adds its
/// own, and for those the code is the name.
struct PaymentMethodInfo {
    QString code;
    bool    needsCode = true;       ///< a voucher or operation number
    bool    active = true;
};

namespace SaleState {
constexpr const char *Paid   = "cobrada";
constexpr const char *Voided = "anulada";
}

/// One thing the service asked for: "Teléfono" 0981 123456.
struct ServiceDatum {
    QString name;
    QString value;
};

/// A service on a sale: a top-up, a bill, a giro. The store takes the money for
/// someone else, or hands it out (`payout`): that money is not the store's, and
/// it never counts as sold. What the store earns is the customer's `fee`, which
/// is charged and carries IVA, and the `commission` the provider pays later.
struct ServiceCharge {
    qint64  serviceId = 0;          ///< 0: the line is an article
    QString name;                   ///< as on the day of the sale
    QString category;               ///< "Recargas", "Pagos", "Giros"
    bool    payout = false;         ///< the store gives `amount` to the customer
    /// A cash withdrawal with a card: the customer's card pays `amount` and
    /// the store hands it over in cash. Nobody else's money: only the fee is in
    /// the sale, and `amount` is in SaleTotals::withdrawals.
    bool    withdrawal = false;
    Money   amount = 0;             ///< always positive: `payout` says which way
    Money   fee = 0;                ///< what the customer pays the store for it
    int     feeVatRate = 10;
    MilliMoney commission = 0;      ///< what the provider owes the store
    /// The provider's balance it moves (ServiceCatalog::accounts()): 0, none.
    qint64  accountId = 0;
    QList<ServiceDatum> data;

    /// What it adds to the sale: the fee, plus the amount or minus it. A
    /// withdrawal adds only its fee.
    Money signedAmount() const { return withdrawal ? 0 : payout ? -amount : amount; }
    /// What it does to the provider's balance: a top-up or a bill uses it, a
    /// giro paid out gives it back.
    Money balanceChange() const { return withdrawal ? 0 : payout ? amount : -amount; }
};

/// A line of the sale being rung up.
struct SaleLine {
    QString  code;
    QString  description;
    QString  unit;                  ///< "un", "kg"
    int      decimals = 0;          ///< of the unit
    Quantity quantity = AguaraQuantity::One;
    Money    unitPrice = 0;         ///< IVA included
    /// A scale label with the price printed on it: that price is the line's
    /// amount, whatever quantity * unitPrice rounds to. 0: none.
    Money    fixedAmount = 0;
    Money    discount = 0;          ///< the cashier's, on this line
    int      vatRate = 10;
    /// The promotion the till gave the line. Apart from `discount`: it counts
    /// against no one's limit, and it is worked out again if the quantity changes.
    qint64   promotionId = 0;       ///< 0: none
    QString  promotionName;         ///< as it was on the day of the sale
    Money    promotionDiscount = 0;
    /// A service instead of an article: then `code` is empty, the quantity is
    /// one and nothing discounts it.
    ServiceCharge service;

    bool isService() const { return service.serviceId != 0; }
};

/// The sale being rung up: it lives in the screen until it is paid or held.
struct SaleDraft {
    QList<SaleLine> lines;
    Money totalDiscount = 0;        ///< on the whole sale
    qint64  customerId = 0;         ///< 0: the final consumer
    QString customerName;
    QString customerDocument;
    /// The customer asked for a factura, not a ticket: see InvoiceService.
    /// Then the customer is the one on the factura: a valid RUC or CI with a
    /// name, or neither ("Sin Nombre").
    bool    invoice = false;
};

/// The factura a sale got, as it was printed. Empty (number 0) for a ticket.
struct InvoiceNumber {
    qint64  timbradoId = 0;
    QString timbrado;               ///< its 8 digits
    QDate   validFrom;
    QDate   validTo;
    QString establishment;          ///< "001"
    QString point;                  ///< "001"
    qint64  number = 0;
    QString address;                ///< of the establishment, if not the main one

    bool issued() const { return number > 0; }
};

/// A line as charged: `discount` includes its share of the sale's discount.
struct SaleItem {
    QString  code;
    QString  description;
    QString  unit;
    int      decimals = 0;
    Quantity quantity = 0;
    Money    unitPrice = 0;
    Money    gross = 0;             ///< before discounts
    Money    discount = 0;
    Money    net = 0;               ///< gross - discount
    int      vatRate = 10;
    Money    vat = 0;               ///< contained in `net`
    qint64   promotionId = 0;       ///< see SaleLine
    QString  promotionName;
    Money    promotionDiscount = 0; ///< the part of `discount` that it gave
    ServiceCharge service;          ///< see SaleLine: `net` is its signedAmount() + fee

    bool isService() const { return service.serviceId != 0; }
};

/// What a sale adds up to. Exact: the items' `net` sum `net`. Before payment
/// there is no rounding and total == net: the customer owes the exact amount.
/// Rounding comes from paying in cash, and only on what is paid in cash (see
/// AguaraSale::cashRounding()); a saved sale has total = net + rounding.
///
/// net = taxed10 + taxed5 + exempt + services. With services paid out, net can
/// be below zero: then the store hands the customer money.
struct SaleTotals {
    QList<SaleItem> items;
    Money gross = 0;
    Money discount = 0;
    Money net = 0;
    Money rounding = 0;             ///< from the cash paid: see cashRounding()
    Money total = 0;                ///< what the customer pays
    Money taxed10 = 0;              ///< amount at 10 %, IVA included
    Money vat10 = 0;
    Money taxed5 = 0;
    Money vat5 = 0;
    Money exempt = 0;
    /// Others' money in the sale: services collected less services paid out.
    /// Not sold, and not in the IVA figures. Their fees are.
    Money services = 0;
    /// Of the items: what the providers owe the store. Not in the sale's money.
    MilliMoney commission = 0;
    /// Cash withdrawals with a card: paid by card on top of `total`, and
    /// handed over in cash. Saved as part of the cash payment's change.
    Money withdrawals = 0;
};

struct SalePayment {
    QString method;
    Money   amount = 0;             ///< what was handed over
    Money   change = 0;             ///< cash only
    QString reference;              ///< voucher or operation code: required unless in cash
};

/// A sale already saved.
struct SaleRecord {
    qint64     id = 0;
    qint64     registerId = 0;
    qint64     sessionId = 0;
    qint64     number = 0;
    QDateTime  when;
    QString    user;
    QString    state;               ///< SaleState
    SaleTotals totals;
    QList<SalePayment> payments;
    QString    voidedBy;
    QDateTime  voidedAt;
    QString    voidReason;
    int        printCount = 0;      ///< tickets so far: after the first, copies
    qint64     customerId = 0;      ///< 0: the final consumer
    QString    customerName;        ///< as it was on the day of the sale
    QString    customerDocument;
    InvoiceNumber invoice;          ///< a factura: its number; a ticket: empty
};

/// A sale charged on this computer that the database doesn't have yet.
struct PendingSale {
    qint64    registerId = 0;
    qint64    number = 0;           ///< 0 until it needs one of its own
    QDateTime when;
    QString   user;
    Money     total = 0;
    QString   error;                ///< why the database refused it; empty while it just waits
};

/// A sale set aside to serve another customer.
struct HeldSale {
    qint64    id = 0;
    QDateTime when;
    QString   user;
    SaleDraft draft;
};

namespace AguaraSale {

/// The smallest coin: an amount paid in cash can't be finer than this. Cards,
/// transfers and other electronic payments have no such limit: they pay the
/// exact amount, to the guaraní.
constexpr Money CashStep = 50;

/// What rounds an amount paid in cash to the nearest CashStep. Pass only the
/// part paid in cash: of 15.625 with 10.000 by card, the 5.625. Below zero, the
/// money the store hands out, it rounds the same way: -70.030 to -70.050.
constexpr Money cashRounding(Money cashAmount)
{
    return cashAmount < 0 ? -((-cashAmount + CashStep / 2) / CashStep * CashStep + cashAmount)
                          : (cashAmount + CashStep / 2) / CashStep * CashStep - cashAmount;
}

/// What is left to pay in cash when `electronic` of `net` went by card or
/// transfer. Cash is always worked out last. It can be 0 with a few guaraníes
/// left: no coin pays them, so they round away. Below zero: what the store
/// hands the customer, in cash.
constexpr Money cashDue(Money net, Money electronic)
{
    return net - electronic + cashRounding(net - electronic);
}

/// Anything but cash: an exact amount, and no change.
AGUARA_EXPORT bool isElectronic(const QString &method);
/// "NC-000012", and back. 0 if it isn't one.
AGUARA_EXPORT QString formatCreditNote(qint64 id);
AGUARA_EXPORT qint64 creditNoteId(const QString &number);
/// "Tarjeta de débito", for the screens and the closing sheet.
AGUARA_EXPORT QString methodName(const QString &method);
/// As a code is kept and compared: trimmed, in capitals.
AGUARA_EXPORT QString normalizeReference(const QString &reference);

/// quantity * unitPrice, or the scale's price. A service: signedAmount() + fee.
AGUARA_EXPORT Money lineGross(const SaleLine &line);
/// What the line costs with its promotion: what the cashier's discounts are on.
AGUARA_EXPORT Money linePromoted(const SaleLine &line);

/// Works a sale out: each line's share of the sale's discount (so the shares
/// add up exactly), IVA line by line with vatIncluded(), and totals by rate.
/// The result is exact: no rounding. Services take no share of the discount,
/// and only their fee has IVA.
AGUARA_EXPORT SaleTotals totals(const SaleDraft &draft);

/// "001-000123": register and number, as printed.
AGUARA_EXPORT QString formatNumber(qint64 registerId, qint64 number);

} // namespace AguaraSale

/// Selling. Provided by the core. A sale needs an open session of this
/// register (see CashService). Every method returns false, 0 or an empty
/// result on failure, with the reason in lastError().
class SalesService {
public:
    virtual ~SalesService() = default;

    /// Charge a sale. Cards and transfers pay exact amounts, each with its code,
    /// and can't exceed the sale: they give no change. What they leave is paid
    /// in cash, the only part that rounds (see cashDue()). No payments at all
    /// is right only if nothing is owed. A sale below zero (services paid out)
    /// takes no cards: its cash payment is saved with the money handed out as
    /// change. A sale with cash withdrawals (SaleTotals::withdrawals) takes
    /// cards for that much more than its total, at least the withdrawals in
    /// cards or transfers, and its cash payment's change includes them.
    /// The account (PaymentMethod::Account) needs the sale's customer with
    /// that much available. Everything is saved in one transaction:
    /// the sale, its lines, the payments, the stock movements and the number.
    /// Returns the sale's id, or 0 if it wasn't charged.
    ///
    /// With `draft.invoice` it's a factura: it takes the next number of the
    /// register's timbrado (InvoiceService::currentTimbrado()), and is refused
    /// if there's none or the customer isn't right for one (see
    /// AguaraInvoice::checkCustomer()). A factura charged without a connection
    /// gets its number here, from what this register knows: it is the only one
    /// that numbers its point of sale.
    ///
    /// The sale goes first to a queue on this computer's disk. Without a
    /// connection it waits there and the id is negative: sale() and
    /// recordPrint() take it, so its ticket prints as usual, with its number.
    /// It reaches the database by itself when the connection comes back. Only
    /// the sale already being rung up can be finished this way: see online().
    virtual qint64 checkout(const SaleDraft &draft, const QList<SalePayment> &payments) = 0;

    /// false: there's no connection with the server. Nothing new can start,
    /// and the screen must not let it: a sale that's on the screen is finished,
    /// and that's all.
    virtual bool online() const = 0;
    /// In the order to offer them. Without `inactive`, those in use. Without a
    /// connection, the last ones known. Credit notes aren't here.
    virtual QList<PaymentMethodInfo> paymentMethods(bool inactive = false) const = 0;
    /// New or changed. Check caja.medios_pago first.
    virtual bool savePaymentMethod(const PaymentMethodInfo &method) = 0;

    /// What the queue holds, oldest first.
    virtual QList<PendingSale> pendingSales() const = 0;
    /// Try to send the queue now. It also happens by itself. true if it's empty.
    virtual bool flushPending() = 0;

    /// The number of a sale, not voided, that already used this code. Empty if
    /// none. Terminals can repeat a number after closing a batch, so a repeat
    /// is not refused here: the screen asks for ventas.comprobante_repetido.
    virtual QString referenceUsedBy(const QString &reference) const = 0;

    virtual std::optional<SaleRecord> sale(qint64 id) const = 0;

    /// Newest first, without their items.
    virtual QList<SaleRecord> sessionSales(qint64 sessionId) const = 0;

    /// Void a sale of the current session: its stock comes back and its cash
    /// leaves the session's expected cash. A credit note gets its balance back;
    /// a card or a transfer is reversed outside the program. A sale with a
    /// return can't be voided. Check ventas.anular first.
    virtual bool voidSale(qint64 id, const QString &reason) = 0;

    /// One more ticket of this sale came out.
    virtual bool recordPrint(qint64 id) = 0;

    /// Set a sale aside, in the database: it survives a restart.
    virtual qint64 holdSale(const SaleDraft &draft) = 0;
    /// This register's held sales, oldest first.
    virtual QList<HeldSale> heldSales() const = 0;
    /// Take one back: it stops being held.
    virtual std::optional<SaleDraft> takeHeldSale(qint64 id) = 0;

    /// Why the last call failed, in Spanish for the user.
    virtual QString lastError() const = 0;
};

#define SalesService_iid "org.AguaraPOS.SalesService/" AGUARA_API_VERSION
Q_DECLARE_INTERFACE(SalesService, SalesService_iid)

#endif // SALESSERVICE_H
