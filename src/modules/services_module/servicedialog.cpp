#include "servicedialog.h"

#include <formcheck.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

enum FieldColumn { FieldName, FieldType, FieldRequired, FieldMin, FieldMax, FieldConfirm };

constexpr Money ExampleAmount = 100000;

QLabel *section(const QString &text)
{
    auto label = new QLabel(text);
    AguaraStyle::setRole(label, AguaraStyle::Section);
    return label;
}

struct TypeName { const char *code; const char *name; };
const TypeName kTypes[] = {
    { ServiceFieldType::Text,     QT_TRANSLATE_NOOP("ServiceDialog", "Texto") },
    { ServiceFieldType::Number,   QT_TRANSLATE_NOOP("ServiceDialog", "Número") },
    { ServiceFieldType::Phone,    QT_TRANSLATE_NOOP("ServiceDialog", "Celular") },
    { ServiceFieldType::Document, QT_TRANSLATE_NOOP("ServiceDialog", "Cédula/RUC") },
};

ServiceField field(const QString &name, const char *type, bool required = true, bool confirm = false)
{
    ServiceField f;
    f.name = name;
    f.type = QString::fromLatin1(type);
    f.required = required;
    f.confirm = confirm;
    return f;
}

/// Gs. 10.000 20.000 50.000: a separator of thousands, or spaces between them.
bool parseAmounts(const QString &text, QList<Money> *amounts)
{
    amounts->clear();
    for (const QString &part : text.split(QRegularExpression(QStringLiteral("[\\s;|/]+")), Qt::SkipEmptyParts)) {
        Money amount = 0;
        if (!AguaraMoney::parse(part, &amount) || amount <= 0)
            return false;
        *amounts << amount;
    }
    return true;
}

/// An empty field is 0.
bool parseMoney(const QLineEdit *edit, Money *amount)
{
    if (edit->text().trimmed().isEmpty()) {
        *amount = 0;
        return true;
    }
    return AguaraMoney::parse(edit->text(), amount) && *amount >= 0;
}

bool parseRateField(const QLineEdit *edit, int *rate)
{
    if (edit->text().trimmed().isEmpty()) {
        *rate = 0;
        return true;
    }
    return AguaraService::parseRate(edit->text(), rate);
}

QString moneyText(Money amount)
{
    return amount != 0 ? AguaraMoney::format(amount) : QString();
}

QString rateText(int rate)
{
    return rate != 0 ? AguaraService::formatRate(rate).remove(QStringLiteral(" %")) : QString();
}

} // namespace

ServiceDialog::ServiceDialog(ServiceCatalog *services, const ServiceInfo &service, QWidget *parent)
    : QDialog(parent), services(services), original(service)
{
    const bool fresh = service.id == 0;
    setWindowTitle(fresh ? tr("Nuevo servicio") : service.name);
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(10);
    auto heading = new QLabel(fresh ? tr("Nuevo servicio") : tr("Modificar servicio"));
    AguaraStyle::setRole(heading, AguaraStyle::Title);
    layout->addWidget(heading);

    auto columns = new QHBoxLayout;
    columns->setSpacing(24);

    auto left = new QVBoxLayout;
    left->setSpacing(8);
    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    if (fresh && service.name.isEmpty()) {
        templates = new QComboBox;
        templates->setObjectName(QStringLiteral("serviceTemplate"));
        templates->addItems({ tr("En blanco"), tr("Recarga de celular"), tr("Pago de factura (ANDE, ESSAP...)"),
                              tr("Giro enviado"), tr("Giro recibido") });
        form->addRow(tr("Partir de:"), templates);
    }
    name = new QLineEdit(service.name);
    name->setObjectName(QStringLiteral("serviceName"));
    name->setPlaceholderText(tr("Recarga Tigo, ANDE, Giro Tigo..."));
    form->addRow(tr("Nombre:"), name);
    category = new QComboBox;
    category->setObjectName(QStringLiteral("serviceCategory"));
    category->setEditable(true);
    QStringList known = services->categories();
    for (const QString &standard : { tr("Recargas"), tr("Pagos de servicios"), tr("Giros") }) {
        if (!known.contains(standard, Qt::CaseInsensitive))
            known << standard;
    }
    category->addItems(known);
    category->setCurrentText(service.category);
    form->addRow(tr("Tipo:"), category);
    collects = new QRadioButton(tr("El cliente paga: recargas, facturas, giros que envía"));
    collects->setObjectName(QStringLiteral("serviceCollects"));
    pays = new QRadioButton(tr("Se entrega al cliente: giros que recibe, retiros de billetera"));
    pays->setObjectName(QStringLiteral("servicePays"));
    withdraws = new QRadioButton(tr("Extracción con tarjeta: se cobra con tarjeta y se entrega en efectivo"));
    withdraws->setObjectName(QStringLiteral("serviceWithdraws"));
    auto way = new QButtonGroup(this);
    way->addButton(collects);
    way->addButton(pays);
    way->addButton(withdraws);
    (service.withdrawal ? withdraws : service.payout ? pays : collects)->setChecked(true);
    auto ways = new QVBoxLayout;
    ways->setSpacing(4);
    ways->addWidget(collects);
    ways->addWidget(pays);
    ways->addWidget(withdraws);
    form->addRow(tr("El dinero:"), ways);
    account = new QComboBox;
    account->setObjectName(QStringLiteral("serviceAccount"));
    account->addItem(tr("Ninguno"), 0);
    for (const ProviderAccount &a : services->accounts(true)) {
        if (a.active || a.id == service.accountId)
            account->addItem(a.name, a.id);
    }
    account->setCurrentIndex(qMax(0, account->findData(service.accountId)));
    account->setToolTip(tr("La línea o la cuenta del proveedor que usa: cada operación mueve su saldo."));
    form->addRow(tr("Saldo que usa:"), account);
    left->addLayout(form);
    left->addWidget(buildMoney());
    left->addStretch();
    columns->addLayout(left, 4);

    auto right = new QVBoxLayout;
    right->setSpacing(8);
    right->addWidget(buildFields(), 1);
    example = new QLabel;
    example->setObjectName(QStringLiteral("serviceExample"));
    example->setWordWrap(true);
    AguaraStyle::setRole(example, AguaraStyle::Info);
    example->setMargin(8);
    right->addWidget(example);
    columns->addLayout(right, 5);
    layout->addLayout(columns, 1);

    error = AguaraForm::errorLabel(QStringLiteral("serviceDialogError"));
    layout->addWidget(error);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    QPushButton *save = buttons->button(QDialogButtonBox::Save);
    save->setText(tr("Guardar"));
    save->setObjectName(QStringLiteral("serviceSave"));
    save->setAutoDefault(false);
    AguaraStyle::setRole(save, AguaraStyle::Primary);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    buttons->button(QDialogButtonBox::Cancel)->setAutoDefault(false);
    connect(buttons, &QDialogButtonBox::accepted, this, &ServiceDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &ServiceDialog::reject);
    layout->addWidget(buttons);
    setMinimumSize(1080, 700);

    for (const ServiceField &f : service.fields)
        addField(f);
    if (templates)
        connect(templates, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ServiceDialog::applyTemplate);
    for (QLineEdit *edit : { minAmount, maxAmount, presets, feeFixed, feeRate, commissionFixed, commissionRate })
        connect(edit, &QLineEdit::textChanged, this, &ServiceDialog::updateExample);
    connect(pays, &QRadioButton::toggled, this, &ServiceDialog::updateExample);
    connect(withdraws, &QRadioButton::toggled, this, [this](bool on) {
        account->setEnabled(!on);
        updateExample();
    });
    account->setEnabled(!withdraws->isChecked());
    connect(feeEditable, &QCheckBox::toggled, this, &ServiceDialog::updateExample);
    connect(feeVat, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ServiceDialog::updateExample);
    updateExample();
    (templates ? static_cast<QWidget *>(templates) : name)->setFocus();
}

QWidget *ServiceDialog::buildMoney()
{
    auto box = new QWidget;
    auto layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->setSpacing(6);

    layout->addWidget(section(tr("MONTO")));
    auto amounts = new QFormLayout;
    amounts->setHorizontalSpacing(12);
    const auto moneyEdit = [](const char *object, Money value) {
        auto edit = new QLineEdit(moneyText(value));
        edit->setObjectName(QLatin1String(object));
        edit->setAlignment(Qt::AlignRight);
        edit->setMaximumWidth(140);
        return edit;
    };
    const auto rateEdit = [](const char *object, int value) {
        auto edit = new QLineEdit(rateText(value));
        edit->setObjectName(QLatin1String(object));
        edit->setAlignment(Qt::AlignRight);
        edit->setMaximumWidth(80);
        edit->setPlaceholderText(QStringLiteral("0"));
        return edit;
    };
    minAmount = moneyEdit("serviceMin", original.minAmount);
    maxAmount = moneyEdit("serviceMax", original.maxAmount);
    minAmount->setPlaceholderText(tr("sin mínimo"));
    maxAmount->setPlaceholderText(tr("sin máximo"));
    auto limits = new QHBoxLayout;
    limits->setSpacing(8);
    limits->addWidget(minAmount);
    limits->addWidget(new QLabel(tr("a")));
    limits->addWidget(maxAmount);
    limits->addStretch();
    amounts->addRow(tr("De:"), limits);
    QStringList preset;
    for (Money amount : original.presetAmounts)
        preset << AguaraMoney::format(amount);
    presets = new QLineEdit(preset.join(QLatin1Char(' ')));
    presets->setObjectName(QStringLiteral("servicePresets"));
    presets->setPlaceholderText(tr("10.000 20.000 50.000: un botón cada uno en la caja"));
    amounts->addRow(tr("Montos rápidos:"), presets);
    layout->addLayout(amounts);

    layout->addWidget(section(tr("CARGO AL CLIENTE: LO COBRA LA TIENDA EN EL TICKET")));
    auto fee = new QHBoxLayout;
    feeFixed = moneyEdit("serviceFeeFixed", original.feeFixed);
    feeFixed->setPlaceholderText(QStringLiteral("0"));
    feeRate = rateEdit("serviceFeeRate", original.feeRate);
    fee->addWidget(new QLabel(tr("Gs.")));
    fee->addWidget(feeFixed);
    fee->addWidget(new QLabel(tr("más")));
    fee->addWidget(feeRate);
    fee->addWidget(new QLabel(tr("% del monto")));
    fee->addStretch();
    layout->addLayout(fee);
    auto feeOptions = new QHBoxLayout;
    feeEditable = new QCheckBox(tr("El cajero puede cambiarlo"));
    feeEditable->setObjectName(QStringLiteral("serviceFeeEditable"));
    feeEditable->setToolTip(tr("Para cargos por tramos: la caja propone el de arriba y el cajero lo corrige."));
    feeEditable->setChecked(original.feeEditable);
    feeOptions->addWidget(feeEditable);
    feeOptions->addStretch();
    feeOptions->addWidget(new QLabel(tr("IVA del cargo:")));
    feeVat = new QComboBox;
    feeVat->setObjectName(QStringLiteral("serviceFeeVat"));
    feeVat->addItem(tr("10 %"), 10);
    feeVat->addItem(tr("5 %"), 5);
    feeVat->addItem(tr("Exento"), 0);
    feeVat->setCurrentIndex(qMax(0, feeVat->findData(original.feeVatRate)));
    feeOptions->addWidget(feeVat);
    layout->addLayout(feeOptions);

    layout->addWidget(section(tr("COMISIÓN: LA PAGA EL PROVEEDOR")));
    auto commission = new QHBoxLayout;
    commissionFixed = moneyEdit("serviceCommissionFixed", original.commissionFixed);
    commissionFixed->setPlaceholderText(QStringLiteral("0"));
    commissionRate = rateEdit("serviceCommissionRate", original.commissionRate);
    commission->addWidget(new QLabel(tr("Gs.")));
    commission->addWidget(commissionFixed);
    commission->addWidget(new QLabel(tr("más")));
    commission->addWidget(commissionRate);
    commission->addWidget(new QLabel(tr("% del monto")));
    commission->addStretch();
    layout->addLayout(commission);
    auto note = new QLabel(tr("El porcentaje admite tres decimales: 1,5 o 0,125. La comisión se guarda exacta, con milésimas de guaraní."));
    note->setWordWrap(true);
    AguaraStyle::setRole(note, AguaraStyle::Muted);
    layout->addWidget(note);
    return box;
}

QWidget *ServiceDialog::buildFields()
{
    auto box = new QWidget;
    auto layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(section(tr("DATOS QUE PIDE LA CAJA")));
    auto hint = new QLabel(tr("En este orden. El primero aparece en el ticket y en la venta junto al nombre: "
                              "el celular, el NIS, el número de contrato."));
    hint->setWordWrap(true);
    AguaraStyle::setRole(hint, AguaraStyle::Muted);
    layout->addWidget(hint);

    fields = new QTableWidget(0, 6);
    fields->setObjectName(QStringLiteral("serviceFields"));
    fields->setHorizontalHeaderLabels({ tr("Dato"), tr("Tipo"), tr("Obligatorio"), tr("Mín."), tr("Máx."), tr("Repetir") });
    fields->setSelectionBehavior(QAbstractItemView::SelectRows);
    fields->setSelectionMode(QAbstractItemView::SingleSelection);
    fields->verticalHeader()->hide();
    fields->horizontalHeader()->setHighlightSections(false);
    fields->horizontalHeader()->setSectionResizeMode(FieldName, QHeaderView::Stretch);
    fields->setColumnWidth(FieldType, 136);
    fields->setColumnWidth(FieldRequired, 104);
    fields->setColumnWidth(FieldMin, 52);
    fields->setColumnWidth(FieldMax, 52);
    fields->setColumnWidth(FieldConfirm, 76);
    fields->verticalHeader()->setDefaultSectionSize(36);
    fields->setToolTip(tr("Mín. y Máx.: el largo de lo que se escribe, 0 para cualquiera. "
                          "Repetir: la caja lo pide dos veces, para no recargar otro número."));
    layout->addWidget(fields, 1);

    auto buttons = new QHBoxLayout;
    auto add = new QPushButton(tr("Agregar dato"));
    add->setObjectName(QStringLiteral("serviceFieldAdd"));
    add->setAutoDefault(false);
    auto remove = new QPushButton(tr("Quitar"));
    remove->setObjectName(QStringLiteral("serviceFieldRemove"));
    remove->setAutoDefault(false);
    auto up = new QPushButton(tr("Subir"));
    up->setAutoDefault(false);
    auto down = new QPushButton(tr("Bajar"));
    down->setAutoDefault(false);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch();
    buttons->addWidget(up);
    buttons->addWidget(down);
    layout->addLayout(buttons);
    connect(add, &QPushButton::clicked, this, [this]() {
        addField(field(tr("Dato %1").arg(fields->rowCount() + 1), ServiceFieldType::Text));
        fields->setCurrentCell(fields->rowCount() - 1, FieldName);
        fields->editItem(fields->item(fields->rowCount() - 1, FieldName));
    });
    connect(remove, &QPushButton::clicked, this, &ServiceDialog::removeField);
    connect(up, &QPushButton::clicked, this, [this]() { moveField(-1); });
    connect(down, &QPushButton::clicked, this, [this]() { moveField(1); });
    return box;
}

void ServiceDialog::addField(const ServiceField &f)
{
    const int row = fields->rowCount();
    fields->insertRow(row);
    fields->setItem(row, FieldName, new QTableWidgetItem(f.name));
    auto type = new QComboBox;
    for (const TypeName &t : kTypes)
        type->addItem(tr(t.name), QString::fromLatin1(t.code));
    type->setCurrentIndex(qMax(0, type->findData(f.type)));
    fields->setCellWidget(row, FieldType, type);
    const auto check = [](bool on) {
        auto item = new QTableWidgetItem;
        item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        return item;
    };
    fields->setItem(row, FieldRequired, check(f.required));
    fields->setItem(row, FieldMin, new QTableWidgetItem(QString::number(f.minLength)));
    fields->setItem(row, FieldMax, new QTableWidgetItem(QString::number(f.maxLength)));
    fields->setItem(row, FieldConfirm, check(f.confirm));
}

void ServiceDialog::removeField()
{
    const int row = fields->currentRow();
    if (row >= 0)
        fields->removeRow(row);
}

void ServiceDialog::moveField(int step)
{
    const int row = fields->currentRow();
    const int target = row + step;
    if (row < 0 || target < 0 || target >= fields->rowCount())
        return;
    ServiceInfo read;
    collect(&read, true);
    if (read.fields.size() != fields->rowCount())
        return;
    read.fields.swapItemsAt(row, target);
    fields->setRowCount(0);
    for (const ServiceField &f : qAsConst(read.fields))
        addField(f);
    fields->setCurrentCell(target, FieldName);
}

void ServiceDialog::applyTemplate(int index)
{
    QList<Money> amounts;
    QList<ServiceField> list;
    bool payout = false;
    QString kind;
    switch (index) {
    case 1:
        kind = tr("Recargas");
        list << field(tr("Celular"), ServiceFieldType::Phone, true, true);
        amounts = { 5000, 10000, 20000, 30000, 50000, 100000 };
        name->setPlaceholderText(tr("Recarga Tigo, Recarga Personal, Recarga Claro..."));
        break;
    case 2:
        kind = tr("Pagos de servicios");
        list << field(tr("NIS o número de cuenta"), ServiceFieldType::Number)
             << field(tr("Titular"), ServiceFieldType::Text, false);
        name->setPlaceholderText(tr("ANDE, ESSAP, COPACO, cable..."));
        break;
    case 3:
        kind = tr("Giros");
        list << field(tr("Cédula de quien envía"), ServiceFieldType::Document)
             << field(tr("Celular de quien recibe"), ServiceFieldType::Phone, true, true);
        name->setPlaceholderText(tr("Giro Tigo enviado..."));
        break;
    case 4:
        kind = tr("Giros");
        payout = true;
        list << field(tr("Cédula de quien recibe"), ServiceFieldType::Document)
             << field(tr("Código del giro"), ServiceFieldType::Text);
        name->setPlaceholderText(tr("Giro Tigo recibido..."));
        break;
    default:
        return;
    }
    category->setCurrentText(kind);
    (payout ? pays : collects)->setChecked(true);
    QStringList preset;
    for (Money amount : qAsConst(amounts))
        preset << AguaraMoney::format(amount);
    presets->setText(preset.join(QLatin1Char(' ')));
    fields->setRowCount(0);
    for (const ServiceField &f : qAsConst(list))
        addField(f);
    name->setFocus();
}

bool ServiceDialog::collect(ServiceInfo *out, bool quiet)
{
    const auto fail = [&](const QString &text, QWidget *where) {
        if (!quiet)
            AguaraForm::showError(error, text, where);
        return false;
    };
    ServiceInfo s = original;
    s.name = name->text().simplified();
    s.category = category->currentText().simplified();
    s.payout = pays->isChecked();
    s.withdrawal = withdraws->isChecked();
    s.accountId = s.withdrawal ? 0 : account->currentData().toLongLong();
    s.feeEditable = feeEditable->isChecked();
    s.feeVatRate = feeVat->currentData().toInt();
    s.fields.clear();
    for (int row = 0; row < fields->rowCount(); ++row) {
        ServiceField f;
        f.name = fields->item(row, FieldName) ? fields->item(row, FieldName)->text().simplified() : QString();
        f.type = static_cast<QComboBox *>(fields->cellWidget(row, FieldType))->currentData().toString();
        f.required = fields->item(row, FieldRequired)->checkState() == Qt::Checked;
        bool ok = true, ok2 = true;
        f.minLength = fields->item(row, FieldMin)->text().trimmed().toInt(&ok);
        f.maxLength = fields->item(row, FieldMax)->text().trimmed().toInt(&ok2);
        f.confirm = fields->item(row, FieldConfirm)->checkState() == Qt::Checked;
        if (!ok || !ok2 || f.minLength < 0 || f.maxLength < 0)
            return fail(tr("Mín. y Máx. del dato %1 son números: el largo, 0 para cualquiera.").arg(row + 1), fields);
        s.fields << f;
    }
    if (!parseMoney(minAmount, &s.minAmount))
        return fail(tr("El monto mínimo no es válido."), minAmount);
    if (!parseMoney(maxAmount, &s.maxAmount))
        return fail(tr("El monto máximo no es válido."), maxAmount);
    if (!parseAmounts(presets->text(), &s.presetAmounts))
        return fail(tr("Los montos rápidos son importes separados por espacios: 10.000 20.000."), presets);
    if (!parseMoney(feeFixed, &s.feeFixed))
        return fail(tr("El cargo fijo no es válido."), feeFixed);
    if (!parseRateField(feeRate, &s.feeRate))
        return fail(tr("El porcentaje del cargo va de 0 a 100, con hasta tres decimales."), feeRate);
    if (!parseMoney(commissionFixed, &s.commissionFixed))
        return fail(tr("La comisión fija no es válida."), commissionFixed);
    if (!parseRateField(commissionRate, &s.commissionRate))
        return fail(tr("El porcentaje de la comisión va de 0 a 100, con hasta tres decimales."), commissionRate);
    *out = s;
    return true;
}

void ServiceDialog::updateExample()
{
    ServiceInfo s;
    if (!collect(&s, true)) {
        example->setText(tr("Revise los importes y porcentajes."));
        return;
    }
    Money amount = ExampleAmount;
    if (s.minAmount > amount)
        amount = s.minAmount;
    if (s.maxAmount > 0 && s.maxAmount < amount)
        amount = s.maxAmount;
    const Money fee = AguaraService::fee(s, amount);
    const MilliMoney commission = AguaraService::commission(s, amount);
    const QString customer = s.withdrawal
        ? tr("el cliente paga %1 con tarjeta y recibe %2 en efectivo").arg(AguaraMoney::formatWithSymbol(amount + fee),
                                                                           AguaraMoney::formatWithSymbol(amount))
        : s.payout
        ? tr("el cliente recibe %1").arg(AguaraMoney::formatWithSymbol(amount - fee))
        : tr("el cliente paga %1").arg(AguaraMoney::formatWithSymbol(amount + fee));
    example->setText(tr("Con %1: %2. La tienda gana %3 de cargo y Gs. %4 de comisión.")
                         .arg(AguaraMoney::formatWithSymbol(amount), customer, AguaraMoney::formatWithSymbol(fee),
                              AguaraMoney::formatMilli(commission)));
}

void ServiceDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        focusNextChild();               // only the button saves
        return;
    }
    QDialog::keyPressEvent(event);
}

void ServiceDialog::accept()
{
    ServiceInfo s;
    if (!collect(&s, false))
        return;
    if (services->saveService(s) == 0) {
        AguaraForm::showError(error, services->lastError());
        return;
    }
    QDialog::accept();
}
