#ifndef INVOICESETTINGSDIALOG_H
#define INVOICESETTINGSDIALOG_H

#include <invoiceservice.h>
#include <printservice.h>

#include <QDialog>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;
QT_END_NAMESPACE

/// Preferencias > Facturación: the taxpayer's data a factura carries, and the
/// timbrados each register prints with. Shared by every register.
class InvoiceSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    InvoiceSettingsDialog(PrintService *print, InvoiceService *invoices, QWidget *parent = nullptr);

    void accept() override;

private:
    QWidget *buildTaxpayerPage(const StoreInfo &store);
    QWidget *buildTimbradoPage();
    void reload();
    void addTimbrado();
    void editTimbrado();
    void toggleTimbrado();
    void showStatus(const QString &text, const char *role);

    PrintService *print;
    InvoiceService *invoices;
    QList<Timbrado> list;
    QTabWidget *tabs;
    QLineEdit *legalName;
    QLineEdit *tradeName;
    QLineEdit *ruc;
    QLineEdit *activity;
    QLineEdit *address;
    QLineEdit *phone;
    QLineEdit *authorization;
    QCheckBox *archiveCopy;
    QTableWidget *table;
    QPushButton *editButton;
    QPushButton *toggleButton;
    QLabel *status;
};

/// One timbrado: as the tax office's authorisation says it.
class TimbradoDialog : public QDialog
{
    Q_OBJECT
public:
    TimbradoDialog(InvoiceService *invoices, const Timbrado &timbrado, QWidget *parent = nullptr);

    qint64 savedId() const { return saved; }
    void accept() override;

private:
    InvoiceService *invoices;
    Timbrado original;
    qint64 saved = 0;
    QLineEdit *number;
    QDateEdit *validFrom;
    QDateEdit *validTo;
    QLineEdit *establishment;
    QLineEdit *point;
    QSpinBox *first;
    QSpinBox *last;
    QComboBox *registerBox;
    QLineEdit *address;
    QLabel *error;
};

#endif // INVOICESETTINGSDIALOG_H
