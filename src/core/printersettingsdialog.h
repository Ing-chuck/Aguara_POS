#ifndef PRINTERSETTINGSDIALOG_H
#define PRINTERSETTINGSDIALOG_H

#include <printservice.h>

#include <QDialog>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
QT_END_NAMESPACE

/// Preferencias > Impresoras: this computer's printers, one for the tickets
/// and, if the facturas don't go to the same one, one for the facturas.
class PrinterSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PrinterSettingsDialog(PrintService *print, QWidget *parent = nullptr);

    void accept() override;

private:
    /// What both pages have.
    struct Page {
        QComboBox *kind = nullptr;
        QComboBox *name = nullptr;
        QComboBox *paper = nullptr;
        QCheckBox *cut = nullptr;
        QPushButton *test = nullptr;
    };

    QWidget *buildTicketPage(const PrinterSettings &settings);
    QWidget *buildInvoicePage(const PrinterSettings &settings, bool own);
    void buildCommon(Page &page, const QString &prefix, const PrinterSettings &settings);
    PrinterSettings settings(const Page &page) const;
    void updateOptions();
    void testPrint(const Page &page);
    bool refuseWithoutName(const Page &page, QWidget *tab);
    void showStatus(const QString &text, const char *role);

    PrintService *print;
    Page tickets;
    Page invoices;
    QCheckBox *everySale;
    QCheckBox *openDrawer;
    QLabel *invoiceHint;
    QLabel *status;
};

#endif // PRINTERSETTINGSDIALOG_H
