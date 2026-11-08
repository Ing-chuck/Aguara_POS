#ifndef INVOICESERVICE_H
#define INVOICESERVICE_H

#include "apiversion.h"
#include "aguara_global.h"
#include "cashservice.h"
#include "salesservice.h"

#include <QDate>
#include <QList>
#include <QString>
#include <QtPlugin>

#include <optional>

/*
    The legal invoice (factura) that AguaraPOS prints itself, as an
    "autoimpresor" authorised by the tax office (SET, today DNIT). What it must
    say comes from Decree 6539/05 as Decree 10797/13 wrote it: article 19 for
    what the paper carries (timbrado, RUC, name, address, activity, numbering,
    validity, who gets each copy) and article 20 for what is filled in at the
    sale (the customer's RUC or CI and name, or "Sin Nombre"; each line with its
    IVA rate; the totals by rate; the IVA; the date; cash or credit).

    The electronic invoice (SIFEN, e-Kuatia) is something else, not this.
*/

/// A timbrado as the tax office granted it for one point of sale: its number,
/// how long it can be used and which numbers. Each register prints with its
/// own point of sale ("punto de expedición"), so a timbrado row belongs to one
/// register. The numbers go 001-001-0000001: establishment, point, number.
struct Timbrado {
    qint64  id = 0;
    QString number;                 ///< 8 digits
    QDate   validFrom;
    QDate   validTo;
    QString establishment;          ///< "001": the tax office gives it
    QString point;                  ///< "001": the store gives it, one per register
    qint64  first = 1;              ///< the numbers authorised, both included
    qint64  last = 0;
    qint64  lastUsed = 0;           ///< read only: the last invoice it printed, first - 1 if none
    qint64  registerId = 0;
    QString registerName;           ///< read only
    /// Of the establishment, if it isn't the main address (StoreInfo::address).
    QString address;
    bool    active = true;

    bool validOn(const QDate &day) const { return active && day >= validFrom && day <= validTo; }
    qint64 left() const { return last - qMax(lastUsed, first - 1); }
    bool used() const { return lastUsed >= first; }
};

namespace AguaraInvoice {

/// Warn this many days before a timbrado expires...
constexpr int WarnDays = 30;
/// ... and when this few numbers are left.
constexpr qint64 WarnNumbers = 200;

/// "001-001-0000123".
AGUARA_EXPORT QString formatNumber(const QString &establishment, const QString &point, qint64 number);
AGUARA_EXPORT QString formatNumber(const InvoiceNumber &invoice);
/// 8 digits.
AGUARA_EXPORT bool validTimbradoNumber(const QString &number);
/// 3 digits, not 000.
AGUARA_EXPORT bool validCode(const QString &code);
/// What is wrong with it, empty if nothing: number, codes, dates, range.
AGUARA_EXPORT QString check(const Timbrado &timbrado);
/// What the till should say before it runs out, empty if nothing.
AGUARA_EXPORT QString warning(const Timbrado &timbrado, const QDate &today);

/// "Sin Nombre": the customer who doesn't want to be identified. The invoice
/// then carries an X for the RUC and the CI.
AGUARA_EXPORT QString anonymousName();
/// "RUC" for "80009735-1", "C.I." for digits only.
AGUARA_EXPORT QString documentLabel(const QString &document);
/// Who an invoice can be for: a valid RUC or CI with a name, or nobody (both
/// empty, "Sin Nombre"). What is wrong, empty if nothing.
AGUARA_EXPORT QString checkCustomer(const QString &name, const QString &document);

} // namespace AguaraInvoice

/// The timbrados. Provided by the core. Facturas are asked for in the sale
/// (SaleDraft::invoice) and printed by the PrintService; this is where their
/// numbers come from. Every method returns false or an empty result on
/// failure, with the reason in lastError().
class InvoiceService {
public:
    virtual ~InvoiceService() = default;

    /// Active ones unless `inactive`, newest first. Without a connection, the
    /// last ones known: a register prints facturas during an outage.
    virtual QList<Timbrado> timbrados(bool inactive = false) const = 0;
    /// New if id == 0. Once it printed an invoice only its end, its last
    /// number, its address and whether it's active can change. Returns the id.
    /// Check sistema.facturacion first.
    virtual qint64 saveTimbrado(const Timbrado &timbrado) = 0;
    virtual bool setTimbradoActive(qint64 id, bool active) = 0;

    /// What a timbrado can be given to.
    virtual QList<CashRegister> registers() const = 0;

    /// The timbrado a register prints with on `day`, if it has one valid then
    /// with numbers left. The newest when two overlap.
    virtual std::optional<Timbrado> currentTimbrado(qint64 registerId, const QDate &day) const = 0;

    virtual QString lastError() const = 0;
};

#define InvoiceService_iid "org.AguaraPOS.InvoiceService/" AGUARA_API_VERSION
Q_DECLARE_INTERFACE(InvoiceService, InvoiceService_iid)

#endif // INVOICESERVICE_H
