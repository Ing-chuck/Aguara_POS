#include "printersettingsdialog.h"

#include <aguarastyle.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

PrinterSettingsDialog::PrinterSettingsDialog(PrintService *print, QWidget *parent)
    : QDialog(parent), print(print)
{
    setWindowTitle(tr("Impresoras"));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(12);
    auto title = new QLabel(tr("Impresoras de este equipo"));
    AguaraStyle::setRole(title, AguaraStyle::Title);
    layout->addWidget(title);

    auto tabs = new QTabWidget;
    tabs->addTab(buildTicketPage(print->printerSettings()), tr("Tickets"));
    tabs->addTab(buildInvoicePage(print->invoicePrinterSettings(), print->hasInvoicePrinter()), tr("Facturas"));
    layout->addWidget(tabs, 1);

    status = new QLabel;
    status->setObjectName(QStringLiteral("printerStatus"));
    status->setWordWrap(true);
    status->hide();
    layout->addWidget(status);

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(tr("Guardar"));
    ok->setDefault(true);
    AguaraStyle::setRole(ok, AguaraStyle::Primary);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    updateOptions();
    resize(540, sizeHint().height());
}

void PrinterSettingsDialog::buildCommon(Page &page, const QString &prefix, const PrinterSettings &s)
{
    page.name = new QComboBox;
    page.name->setObjectName(prefix + QStringLiteral("Name"));
    page.name->addItems(print->printers());
    if (!s.name.isEmpty() && page.name->findText(s.name) < 0)
        page.name->addItem(s.name);         // unplugged today: don't lose it
    page.name->setCurrentText(s.name);

    page.paper = new QComboBox;
    page.paper->setObjectName(prefix + QStringLiteral("Paper"));
    page.paper->addItem(tr("80 mm (48 columnas)"), 48);
    page.paper->addItem(tr("58 mm (32 columnas)"), 32);
    page.paper->setCurrentIndex(qMax(0, page.paper->findData(s.columns)));

    page.cut = new QCheckBox(tr("Cortar el papel"));
    page.cut->setObjectName(prefix + QStringLiteral("Cut"));
    page.cut->setChecked(s.cut);

    page.test = new QPushButton(tr("Imprimir prueba"));
    page.test->setObjectName(prefix + QStringLiteral("Test"));
    page.test->setAutoDefault(false);

    connect(page.kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PrinterSettingsDialog::updateOptions);
    const Page *which = &page;
    connect(page.test, &QPushButton::clicked, this, [this, which]() { testPrint(*which); });
}

QWidget *PrinterSettingsDialog::buildTicketPage(const PrinterSettings &s)
{
    tickets.kind = new QComboBox;
    tickets.kind->setObjectName(QStringLiteral("printerKind"));
    tickets.kind->addItem(tr("Sin impresora"), int(PrinterKind::None));
    tickets.kind->addItem(tr("Térmica de tickets (ESC/POS)"), int(PrinterKind::Thermal));
    tickets.kind->addItem(tr("Impresora común (A4)"), int(PrinterKind::System));
    tickets.kind->setCurrentIndex(tickets.kind->findData(int(s.kind)));
    buildCommon(tickets, QStringLiteral("printer"), s);

    everySale = new QCheckBox(tr("Imprimir el ticket de cada venta"));
    everySale->setObjectName(QStringLiteral("printerEverySale"));
    everySale->setChecked(s.printEverySale);
    openDrawer = new QCheckBox(tr("Abrir el cajón al cobrar en efectivo"));
    openDrawer->setObjectName(QStringLiteral("printerOpenDrawer"));
    openDrawer->setChecked(s.openDrawerOnCash);

    auto page = new QWidget;
    auto form = new QFormLayout(page);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    form->addRow(tr("Tipo:"), tickets.kind);
    form->addRow(tr("Impresora:"), tickets.name);
    form->addRow(tr("Papel:"), tickets.paper);
    form->addRow(QString(), everySale);
    form->addRow(QString(), openDrawer);
    form->addRow(QString(), tickets.cut);
    form->addRow(QString(), tickets.test);
    return page;
}

QWidget *PrinterSettingsDialog::buildInvoicePage(const PrinterSettings &s, bool own)
{
    invoices.kind = new QComboBox;
    invoices.kind->setObjectName(QStringLiteral("invoicePrinterKind"));
    invoices.kind->addItem(tr("La misma impresora de los tickets"), int(PrinterKind::None));
    invoices.kind->addItem(tr("Térmica (ESC/POS)"), int(PrinterKind::Thermal));
    invoices.kind->addItem(tr("Impresora común (A4)"), int(PrinterKind::System));
    invoices.kind->setCurrentIndex(invoices.kind->findData(int(own ? s.kind : PrinterKind::None)));
    PrinterSettings shown = s;
    if (!own)
        shown = PrinterSettings();          // the tickets' are on their own page
    buildCommon(invoices, QStringLiteral("invoicePrinter"), shown);

    invoiceHint = new QLabel;
    invoiceHint->setObjectName(QStringLiteral("invoicePrinterHint"));
    invoiceHint->setWordWrap(true);
    AguaraStyle::setRole(invoiceHint, AguaraStyle::Muted);

    auto page = new QWidget;
    auto form = new QFormLayout(page);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    form->addRow(tr("Imprimir en:"), invoices.kind);
    form->addRow(tr("Impresora:"), invoices.name);
    form->addRow(tr("Papel:"), invoices.paper);
    form->addRow(QString(), invoices.cut);
    form->addRow(QString(), invoices.test);
    form->addRow(QString(), invoiceHint);
    return page;
}

PrinterSettings PrinterSettingsDialog::settings(const Page &page) const
{
    PrinterSettings s;
    s.kind = PrinterKind(page.kind->currentData().toInt());
    s.name = page.name->currentText();
    s.columns = page.paper->currentData().toInt();
    s.cut = page.cut->isChecked();
    if (&page == &tickets) {
        s.printEverySale = everySale->isChecked();
        s.openDrawerOnCash = openDrawer->isChecked();
    }
    return s;
}

void PrinterSettingsDialog::updateOptions()
{
    for (const Page *page : { &tickets, &invoices }) {
        const auto selected = PrinterKind(page->kind->currentData().toInt());
        const bool printing = selected != PrinterKind::None;
        page->name->setEnabled(printing);
        page->test->setEnabled(printing);
        page->paper->setEnabled(selected == PrinterKind::Thermal);
        page->cut->setEnabled(selected == PrinterKind::Thermal);
    }
    const auto ticketKind = PrinterKind(tickets.kind->currentData().toInt());
    everySale->setEnabled(ticketKind != PrinterKind::None);
    openDrawer->setEnabled(ticketKind == PrinterKind::Thermal);     // the drawer hangs from the thermal printer

    const bool own = PrinterKind(invoices.kind->currentData().toInt()) != PrinterKind::None;
    if (own)
        invoiceHint->setText(tr("Cada factura sale siempre en esta impresora, con su duplicado si así se eligió en "
                                "Facturación. El cajón sigue abriéndose desde la impresora de tickets."));
    else if (ticketKind == PrinterKind::None)
        invoiceHint->setText(tr("Sin impresora de tickets, las facturas de este equipo no van a salir."));
    else
        invoiceHint->setText(tr("Las facturas salen en la impresora de tickets, aunque no se imprima cada venta."));
}

void PrinterSettingsDialog::testPrint(const Page &page)
{
    if (print->printTest(settings(page)))
        showStatus(tr("Prueba enviada a %1.").arg(page.name->currentText()), AguaraStyle::Success);
    else
        showStatus(print->lastError(), AguaraStyle::Error);
}

void PrinterSettingsDialog::showStatus(const QString &text, const char *role)
{
    status->setText(text);
    AguaraStyle::setRole(status, role);
    status->show();
}

bool PrinterSettingsDialog::refuseWithoutName(const Page &page, QWidget *tab)
{
    if (PrinterKind(page.kind->currentData().toInt()) == PrinterKind::None || !page.name->currentText().isEmpty())
        return false;
    findChild<QTabWidget *>()->setCurrentWidget(tab);
    showStatus(tr("Elija la impresora."), AguaraStyle::Error);
    page.name->setFocus();
    return true;
}

void PrinterSettingsDialog::accept()
{
    auto tabs = findChild<QTabWidget *>();
    if (refuseWithoutName(tickets, tabs->widget(0)) || refuseWithoutName(invoices, tabs->widget(1)))
        return;
    print->savePrinterSettings(settings(tickets));
    print->saveInvoicePrinterSettings(settings(invoices));      // a kind None: the tickets' printer
    QDialog::accept();
}
