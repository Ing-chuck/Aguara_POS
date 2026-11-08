#include "invoicesettingsdialog.h"

#include <aguarastyle.h>
#include <customerservice.h>
#include <formcheck.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

enum Column { Number, Point, Validity, Numbers, Next, Register, State, ColumnCount };

QString day(const QDate &date)
{
    return date.toString(QStringLiteral("dd/MM/yyyy"));
}

} // namespace

InvoiceSettingsDialog::InvoiceSettingsDialog(PrintService *print, InvoiceService *invoices, QWidget *parent)
    : QDialog(parent), print(print), invoices(invoices)
{
    setWindowTitle(tr("Facturación"));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(12);
    auto title = new QLabel(tr("Facturación"));
    AguaraStyle::setRole(title, AguaraStyle::Title);
    layout->addWidget(title);
    auto intro = new QLabel(tr("Facturas impresas por el programa como autoimpresor, con el timbrado que otorga la "
                               "DNIT (ex SET). Cada caja imprime con su propio punto de expedición. En la venta, el "
                               "cajero elige ticket o factura."));
    intro->setWordWrap(true);
    AguaraStyle::setRole(intro, AguaraStyle::Muted);
    layout->addWidget(intro);

    tabs = new QTabWidget;
    tabs->addTab(buildTaxpayerPage(print->storeInfo()), tr("Datos del contribuyente"));
    tabs->addTab(buildTimbradoPage(), tr("Timbrados"));
    layout->addWidget(tabs, 1);

    status = new QLabel;
    status->setObjectName(QStringLiteral("invoiceStatus"));
    status->setWordWrap(true);
    status->hide();
    layout->addWidget(status);

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(tr("Guardar"));
    ok->setDefault(true);
    AguaraStyle::setRole(ok, AguaraStyle::Primary);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cerrar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    reload();
    resize(940, 640);
}

QWidget *InvoiceSettingsDialog::buildTaxpayerPage(const StoreInfo &store)
{
    const auto field = [](const QString &text, const char *name, const QString &placeholder = QString()) {
        auto edit = new QLineEdit(text);
        edit->setObjectName(QLatin1String(name));
        edit->setPlaceholderText(placeholder);
        return edit;
    };
    legalName = field(store.legalName, "invoiceLegalName", tr("Comercial Ejemplo S.A., o nombre y apellido"));
    tradeName = field(store.name, "invoiceTradeName", tr("Como lo conoce la gente"));
    ruc = field(store.ruc, "invoiceRuc", QStringLiteral("80009735-1"));
    activity = field(store.activity, "invoiceActivity", tr("Comercio al por menor de productos alimenticios"));
    address = field(store.address, "invoiceAddress", tr("La dirección principal declarada en el RUC"));
    phone = field(store.phone, "invoicePhone");
    authorization = field(store.authorization, "invoiceAuthorization",
                          tr("Autorizado como autoimpresor por la DNIT, solicitud N° ..."));
    archiveCopy = new QCheckBox(tr("Imprimir también el duplicado para el archivo tributario"));
    archiveCopy->setObjectName(QStringLiteral("invoiceArchiveCopy"));
    archiveCopy->setChecked(store.invoiceCopy);

    auto page = new QWidget;
    auto form = new QFormLayout(page);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    form->addRow(AguaraForm::required(tr("Razón social:")), legalName);
    form->addRow(AguaraForm::required(tr("Nombre de fantasía:")), tradeName);
    form->addRow(AguaraForm::required(tr("RUC:")), ruc);
    form->addRow(AguaraForm::required(tr("Actividad económica:")), activity);
    form->addRow(AguaraForm::required(tr("Domicilio principal:")), address);
    form->addRow(tr("Teléfono:"), phone);
    form->addRow(tr("Autorización:"), authorization);
    form->addRow(QString(), archiveCopy);
    auto note = new QLabel(tr("Todo esto sale en cada factura tal como está declarado en el RUC. La dirección de una "
                              "sucursal va en su timbrado. Confirme con su contador el texto de la autorización y si "
                              "debe imprimir el duplicado."));
    note->setWordWrap(true);
    AguaraStyle::setRole(note, AguaraStyle::Muted);
    form->addRow(QString(), note);
    form->addRow(QString(), AguaraForm::requiredNote());
    return page;
}

QWidget *InvoiceSettingsDialog::buildTimbradoPage()
{
    table = new QTableWidget(0, ColumnCount);
    table->setObjectName(QStringLiteral("timbradoTable"));
    table->setHorizontalHeaderLabels({ tr("Timbrado"), tr("Punto"), tr("Vigencia"), tr("Números"), tr("Próxima"),
                                       tr("Caja"), tr("Estado") });
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(Number, 96);
    table->setColumnWidth(Point, 84);
    table->setColumnWidth(Validity, 200);
    table->setColumnWidth(Numbers, 120);
    table->setColumnWidth(Next, 150);
    table->setColumnWidth(Register, 90);

    auto add = new QPushButton(tr("Agregar..."));
    add->setObjectName(QStringLiteral("timbradoAdd"));
    add->setAutoDefault(false);
    editButton = new QPushButton(tr("Modificar..."));
    editButton->setObjectName(QStringLiteral("timbradoEdit"));
    editButton->setAutoDefault(false);
    toggleButton = new QPushButton(tr("Dar de baja"));
    toggleButton->setObjectName(QStringLiteral("timbradoToggle"));
    toggleButton->setAutoDefault(false);
    connect(add, &QPushButton::clicked, this, &InvoiceSettingsDialog::addTimbrado);
    connect(editButton, &QPushButton::clicked, this, &InvoiceSettingsDialog::editTimbrado);
    connect(toggleButton, &QPushButton::clicked, this, &InvoiceSettingsDialog::toggleTimbrado);
    connect(table, &QTableWidget::itemDoubleClicked, this, &InvoiceSettingsDialog::editTimbrado);
    connect(table, &QTableWidget::itemSelectionChanged, this, [this]() {
        const int row = table->currentRow();
        editButton->setEnabled(row >= 0);
        toggleButton->setEnabled(row >= 0);
        if (row >= 0 && row < list.size())
            toggleButton->setText(list.at(row).active ? tr("Dar de baja") : tr("Volver a usar"));
    });

    auto buttons = new QHBoxLayout;
    buttons->addWidget(add);
    buttons->addWidget(editButton);
    buttons->addWidget(toggleButton);
    buttons->addStretch();

    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    auto note = new QLabel(tr("Cargue cada timbrado como figura en la autorización de la DNIT: su número, la vigencia, "
                              "el establecimiento, el punto de expedición y los números autorizados. Cada punto es de "
                              "una caja. La numeración no se salta ni se repite, también sin conexión."));
    note->setWordWrap(true);
    AguaraStyle::setRole(note, AguaraStyle::Muted);
    layout->addWidget(note);
    layout->addWidget(table, 1);
    layout->addLayout(buttons);
    return page;
}

void InvoiceSettingsDialog::reload()
{
    list = invoices->timbrados(true);
    const QDate today = QDate::currentDate();
    table->setRowCount(list.size());
    for (int row = 0; row < list.size(); ++row) {
        const Timbrado &t = list.at(row);
        QString state = t.active ? tr("En uso") : tr("De baja");
        if (t.active && today > t.validTo)
            state = tr("Vencido");
        else if (t.active && today < t.validFrom)
            state = tr("Desde el %1").arg(day(t.validFrom));
        else if (t.active && t.left() <= 0)
            state = tr("Sin números");
        else if (t.active && !AguaraInvoice::warning(t, today).isEmpty())
            state = tr("Por terminar");
        const QStringList cells = {
            t.number, QStringLiteral("%1-%2").arg(t.establishment, t.point),
            QStringLiteral("%1 al %2").arg(day(t.validFrom), day(t.validTo)),
            QStringLiteral("%1 a %2").arg(t.first).arg(t.last),
            t.left() > 0 ? AguaraInvoice::formatNumber(t.establishment, t.point, qMax(t.lastUsed, t.first - 1) + 1)
                         : tr("ninguna"),
            t.registerName, state,
        };
        for (int column = 0; column < ColumnCount; ++column)
            table->setItem(row, column, new QTableWidgetItem(cells.at(column)));
    }
    editButton->setEnabled(false);
    toggleButton->setEnabled(false);
}

void InvoiceSettingsDialog::addTimbrado()
{
    Timbrado t;
    t.validFrom = QDate::currentDate();
    t.validTo = t.validFrom.addYears(1).addDays(-1);
    t.establishment = QStringLiteral("001");
    t.point = QStringLiteral("001");
    t.last = 9999999;
    // The next one usually continues the same point's numbering
    if (!list.isEmpty()) {
        const Timbrado &latest = list.first();
        t.establishment = latest.establishment;
        t.point = latest.point;
        t.registerId = latest.registerId;
        t.address = latest.address;
        t.first = qMax(latest.lastUsed, latest.first - 1) + 1;
        t.validFrom = latest.validTo.addDays(1);
        t.validTo = t.validFrom.addYears(1).addDays(-1);
    }
    TimbradoDialog dialog(invoices, t, this);
    if (dialog.exec() == QDialog::Accepted) {
        reload();
        showStatus(tr("Timbrado guardado."), AguaraStyle::Success);
    }
}

void InvoiceSettingsDialog::editTimbrado()
{
    const int row = table->currentRow();
    if (row < 0 || row >= list.size())
        return;
    TimbradoDialog dialog(invoices, list.at(row), this);
    if (dialog.exec() == QDialog::Accepted) {
        reload();
        showStatus(tr("Timbrado guardado."), AguaraStyle::Success);
    }
}

void InvoiceSettingsDialog::toggleTimbrado()
{
    const int row = table->currentRow();
    if (row < 0 || row >= list.size())
        return;
    const Timbrado t = list.at(row);
    if (t.active && !AguaraForm::confirmRemoval(this, tr("Dar de baja el timbrado"),
            tr("La caja %1 deja de imprimir facturas con el timbrado %2. Las facturas ya impresas no cambian.")
                .arg(t.registerName, t.number), tr("Dar de baja")))
        return;
    if (invoices->setTimbradoActive(t.id, !t.active)) {
        reload();
        showStatus(t.active ? tr("Timbrado %1 dado de baja.").arg(t.number) : tr("Timbrado %1 en uso.").arg(t.number),
                   AguaraStyle::Success);
    } else {
        showStatus(invoices->lastError(), AguaraStyle::Error);
    }
}

void InvoiceSettingsDialog::showStatus(const QString &text, const char *role)
{
    status->setText(text);
    AguaraStyle::setRole(status, role);
    status->show();
}

void InvoiceSettingsDialog::accept()
{
    const auto refuse = [this](QLineEdit *field, const QString &text) {
        tabs->setCurrentIndex(0);
        showStatus(text, AguaraStyle::Error);
        field->setFocus();
        field->selectAll();
    };
    const QList<std::pair<QLineEdit *, QString>> required = {
        { legalName, tr("Escriba la razón social, o el nombre y apellido del contribuyente.") },
        { tradeName, tr("Escriba el nombre del comercio: encabeza los tickets y las facturas.") },
        { ruc, tr("Escriba el RUC del contribuyente.") },
        { activity, tr("Escriba la actividad económica declarada en el RUC.") },
        { address, tr("Escriba el domicilio principal declarado en el RUC.") },
    };
    for (const auto &field : required) {
        if (field.first->text().trimmed().isEmpty()) {
            refuse(field.first, field.second);
            return;
        }
    }
    if (!AguaraCustomer::validRuc(ruc->text().trimmed())) {
        refuse(ruc, tr("El RUC no es válido: revise el número y su dígito verificador (80009735-1)."));
        return;
    }
    if (!AguaraForm::validPhone(phone->text())) {
        refuse(phone, tr("El teléfono lleva solo números, por ejemplo 021 555 123."));
        return;
    }
    StoreInfo store = print->storeInfo();       // the footer stays as it is
    store.legalName = legalName->text().trimmed();
    store.name = tradeName->text().trimmed();
    store.ruc = ruc->text().trimmed();
    store.activity = activity->text().trimmed();
    store.address = address->text().trimmed();
    store.phone = phone->text().trimmed();
    store.authorization = authorization->text().trimmed();
    store.invoiceCopy = archiveCopy->isChecked();
    if (!print->saveStoreInfo(store)) {
        showStatus(print->lastError(), AguaraStyle::Error);
        return;
    }
    QDialog::accept();
}

// --- one timbrado ------------------------------------------------------------

TimbradoDialog::TimbradoDialog(InvoiceService *invoices, const Timbrado &timbrado, QWidget *parent)
    : QDialog(parent), invoices(invoices), original(timbrado)
{
    setWindowTitle(timbrado.id == 0 ? tr("Nuevo timbrado") : tr("Timbrado %1").arg(timbrado.number));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(12);
    auto title = new QLabel(windowTitle());
    AguaraStyle::setRole(title, AguaraStyle::Title);
    layout->addWidget(title);

    const auto digits = [this](int count) {
        return new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,%1}").arg(count)), this);
    };
    number = new QLineEdit(timbrado.number);
    number->setObjectName(QStringLiteral("timbradoNumber"));
    number->setValidator(digits(8));
    number->setPlaceholderText(QStringLiteral("12345678"));
    validFrom = new QDateEdit(timbrado.validFrom);
    validFrom->setObjectName(QStringLiteral("timbradoFrom"));
    validFrom->setCalendarPopup(true);
    validFrom->setDisplayFormat(QStringLiteral("dd/MM/yyyy"));
    validTo = new QDateEdit(timbrado.validTo);
    validTo->setObjectName(QStringLiteral("timbradoTo"));
    validTo->setCalendarPopup(true);
    validTo->setDisplayFormat(QStringLiteral("dd/MM/yyyy"));
    AguaraForm::keepInOrder(validFrom, validTo);
    establishment = new QLineEdit(timbrado.establishment);
    establishment->setObjectName(QStringLiteral("timbradoEstablishment"));
    establishment->setValidator(digits(3));
    establishment->setMaximumWidth(70);
    point = new QLineEdit(timbrado.point);
    point->setObjectName(QStringLiteral("timbradoPoint"));
    point->setValidator(digits(3));
    point->setMaximumWidth(70);
    first = new QSpinBox;
    first->setObjectName(QStringLiteral("timbradoFirst"));
    first->setRange(1, 9999999);
    first->setValue(int(timbrado.first));
    last = new QSpinBox;
    last->setObjectName(QStringLiteral("timbradoLast"));
    last->setRange(1, 9999999);
    last->setValue(int(qMax<qint64>(timbrado.last, 1)));
    registerBox = new QComboBox;
    registerBox->setObjectName(QStringLiteral("timbradoRegister"));
    for (const CashRegister &r : invoices->registers())
        registerBox->addItem(QStringLiteral("%1 (%2)").arg(r.name, r.station), r.id);
    registerBox->setCurrentIndex(qMax(0, registerBox->findData(timbrado.registerId)));
    address = new QLineEdit(timbrado.address);
    address->setObjectName(QStringLiteral("timbradoAddress"));
    address->setPlaceholderText(tr("Solo si no es el domicilio principal"));

    auto pointRow = new QHBoxLayout;
    pointRow->setSpacing(8);
    pointRow->addWidget(establishment);
    pointRow->addWidget(new QLabel(QStringLiteral("-")));
    pointRow->addWidget(point);
    pointRow->addStretch();
    auto validity = new QHBoxLayout;
    validity->setSpacing(8);
    validity->addWidget(validFrom);
    validity->addWidget(new QLabel(tr("al")));
    validity->addWidget(validTo);
    validity->addStretch();
    auto numbers = new QHBoxLayout;
    numbers->setSpacing(8);
    numbers->addWidget(first);
    numbers->addWidget(new QLabel(tr("a")));
    numbers->addWidget(last);
    numbers->addStretch();

    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    form->addRow(AguaraForm::required(tr("Timbrado N°:")), number);
    form->addRow(AguaraForm::required(tr("Vigencia:")), validity);
    form->addRow(AguaraForm::required(tr("Establecimiento - punto:")), pointRow);
    form->addRow(AguaraForm::required(tr("Números autorizados:")), numbers);
    form->addRow(AguaraForm::required(tr("Caja que lo imprime:")), registerBox);
    form->addRow(tr("Dirección del local:"), address);
    layout->addLayout(form);

    if (timbrado.used()) {
        // What facturas already carry stays as it was
        for (QWidget *w : std::initializer_list<QWidget *>{ number, validFrom, establishment, point, first, registerBox })
            w->setEnabled(false);
        auto used = new QLabel(tr("Ya imprimió facturas hasta la %1: solo cambian el fin de la vigencia, el último "
                                  "número y la dirección.")
                                   .arg(AguaraInvoice::formatNumber(timbrado.establishment, timbrado.point, timbrado.lastUsed)));
        used->setWordWrap(true);
        AguaraStyle::setRole(used, AguaraStyle::Muted);
        layout->addWidget(used);
    }

    error = AguaraForm::errorLabel(QStringLiteral("timbradoError"));
    layout->addWidget(error);
    layout->addWidget(AguaraForm::requiredNote());

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(tr("Guardar"));
    ok->setDefault(true);
    AguaraStyle::setRole(ok, AguaraStyle::Primary);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    setMinimumWidth(520);
}

void TimbradoDialog::accept()
{
    Timbrado t = original;
    t.number = number->text().trimmed();
    t.validFrom = validFrom->date();
    t.validTo = validTo->date();
    t.establishment = establishment->text().trimmed();
    t.point = point->text().trimmed();
    t.first = first->value();
    t.last = last->value();
    t.registerId = registerBox->currentData().toLongLong();
    t.address = address->text().trimmed();
    const QString wrong = AguaraInvoice::check(t);
    if (!wrong.isEmpty()) {
        AguaraForm::showError(error, wrong);
        return;
    }
    saved = invoices->saveTimbrado(t);
    if (saved == 0) {
        AguaraForm::showError(error, invoices->lastError());
        return;
    }
    QDialog::accept();
}
