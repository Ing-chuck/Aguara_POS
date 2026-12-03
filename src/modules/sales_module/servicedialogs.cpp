#include "servicedialogs.h"
#include "saledialogs.h"

#include <formcheck.h>

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

// --- ServicePickDialog -------------------------------------------------------

ServicePickDialog::ServicePickDialog(const QList<ServiceInfo> &services, QWidget *parent)
    : QDialog(parent), all(services)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Servicio"),
                                       tr("Elija el tipo con las flechas izquierda y derecha, y el servicio con arriba y abajo. "
                                          "Escriba para buscar."));
    search = new QLineEdit;
    search->setObjectName(QStringLiteral("servicePickSearch"));
    search->setPlaceholderText(tr("Buscar un servicio"));
    AguaraStyle::searchField(search);
    search->installEventFilter(this);
    layout->addWidget(search);

    auto lists = new QHBoxLayout;
    categoryList = new QListWidget;
    categoryList->setObjectName(QStringLiteral("servicePickCategories"));
    categoryList->setFocusPolicy(Qt::NoFocus);
    categoryList->setFixedWidth(200);
    serviceList = new QListWidget;
    serviceList->setObjectName(QStringLiteral("servicePickServices"));
    serviceList->setFocusPolicy(Qt::NoFocus);
    lists->addWidget(categoryList);
    lists->addWidget(serviceList, 1);
    layout->addLayout(lists, 1);

    QStringList categories;
    for (const ServiceInfo &s : qAsConst(all)) {
        if (!categories.contains(s.category))
            categories << s.category;
    }
    categoryList->addItems(categories);
    categoryList->setCurrentRow(0);

    layout->addWidget(acceptCancel(this, tr("Elegir")));
    setMinimumSize(620, 420);

    connect(search, &QLineEdit::textChanged, this, &ServicePickDialog::showCategory);
    connect(categoryList, &QListWidget::currentRowChanged, this, [this]() {
        if (!search->text().isEmpty())
            search->clear();            // it shows the category chosen
        showCategory();
    });
    connect(serviceList, &QListWidget::itemDoubleClicked, this, &ServicePickDialog::accept);
    showCategory();
    search->setFocus();
}

void ServicePickDialog::showCategory()
{
    const QString text = search->text().trimmed();
    const QString category = categoryList->currentItem() ? categoryList->currentItem()->text() : QString();
    shown.clear();
    serviceList->clear();
    for (int i = 0; i < all.size(); ++i) {
        const ServiceInfo &s = all.at(i);
        const bool match = text.isEmpty() ? s.category == category
                                          : s.name.contains(text, Qt::CaseInsensitive)
                                            || s.category.contains(text, Qt::CaseInsensitive);
        if (!match)
            continue;
        shown << i;
        QString label = text.isEmpty() ? s.name : QStringLiteral("%1  ·  %2").arg(s.name, s.category);
        if (s.withdrawal)
            label += tr("  ·  extracción con tarjeta");
        else if (s.payout)
            label += tr("  ·  se entrega al cliente");
        serviceList->addItem(label);
    }
    serviceList->setCurrentRow(shown.isEmpty() ? -1 : 0);
}

bool ServicePickDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != search || event->type() != QEvent::KeyPress)
        return QDialog::eventFilter(watched, event);
    const auto key = static_cast<QKeyEvent *>(event);
    switch (key->key()) {
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int row = serviceList->currentRow() + (key->key() == Qt::Key_Down ? 1 : -1);
        if (row >= 0 && row < serviceList->count())
            serviceList->setCurrentRow(row);
        return true;
    }
    case Qt::Key_Left:
    case Qt::Key_Right: {
        if (!search->text().isEmpty())
            return false;               // moving in the text
        const int row = categoryList->currentRow() + (key->key() == Qt::Key_Right ? 1 : -1);
        if (row >= 0 && row < categoryList->count())
            categoryList->setCurrentRow(row);
        return true;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
        accept();
        return true;
    default:
        return false;
    }
}

void ServicePickDialog::accept()
{
    const int row = serviceList->currentRow();
    if (row < 0 || row >= shown.size())
        return;
    picked = shown.at(row);
    QDialog::accept();
}

ServiceInfo ServicePickDialog::chosen() const
{
    return picked >= 0 ? all.at(picked) : ServiceInfo();
}

// --- ServiceFormDialog -------------------------------------------------------

namespace {

QString placeholderFor(const ServiceField &field)
{
    if (field.type == QLatin1String(ServiceFieldType::Phone))
        return QObject::tr("0981 123456");
    if (field.type == QLatin1String(ServiceFieldType::Document))
        return QObject::tr("Cédula o RUC");
    if (field.type == QLatin1String(ServiceFieldType::Number))
        return QObject::tr("Solo números");
    return QString();
}

} // namespace

ServiceFormDialog::ServiceFormDialog(const ServiceInfo &service, const ServiceCharge *existing, QWidget *parent)
    : QDialog(parent), service(service)
{
    QString subtitle = service.category;
    if (service.withdrawal)
        subtitle += QStringLiteral(" · ") + tr("se cobra con tarjeta y se entrega en efectivo");
    else if (service.payout)
        subtitle += QStringLiteral(" · ") + tr("se entrega el dinero al cliente");
    QVBoxLayout *layout = dialogHeader(this, service.name, subtitle);

    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    for (int i = 0; i < service.fields.size(); ++i) {
        const ServiceField &field = service.fields.at(i);
        auto edit = new QLineEdit;
        edit->setObjectName(QStringLiteral("serviceField_%1").arg(i));
        edit->setPlaceholderText(placeholderFor(field));
        if (existing) {
            for (const ServiceDatum &datum : existing->data) {
                if (datum.name == field.name)
                    edit->setText(datum.value);
            }
        }
        form->addRow(field.required ? field.name + QLatin1Char(':') : tr("%1 (opcional):").arg(field.name), edit);
        values << edit;
        order << edit;
        QLineEdit *repeat = nullptr;
        if (field.confirm) {
            repeat = new QLineEdit;
            repeat->setObjectName(QStringLiteral("serviceRepeat_%1").arg(i));
            repeat->setPlaceholderText(tr("Escríbalo otra vez"));
            if (existing)
                repeat->setText(edit->text());
            form->addRow(tr("Repetir %1:").arg(field.name.toLower()), repeat);
            order << repeat;
        }
        repeats << repeat;
    }

    amountEdit = new QLineEdit;
    amountEdit->setObjectName(QStringLiteral("serviceAmount"));
    amountEdit->setAlignment(Qt::AlignRight);
    QString limits;
    if (service.minAmount > 0 && service.maxAmount > 0)
        limits = tr("De %1 a %2").arg(AguaraMoney::format(service.minAmount), AguaraMoney::format(service.maxAmount));
    else if (service.minAmount > 0)
        limits = tr("Desde %1").arg(AguaraMoney::format(service.minAmount));
    else if (service.maxAmount > 0)
        limits = tr("Hasta %1").arg(AguaraMoney::format(service.maxAmount));
    amountEdit->setPlaceholderText(limits);
    if (existing)
        amountEdit->setText(AguaraMoney::format(existing->amount));
    form->addRow(service.withdrawal ? tr("Monto a extraer:") : service.payout ? tr("Monto a entregar:") : tr("Monto:"), amountEdit);
    order << amountEdit;

    if (!service.presetAmounts.isEmpty()) {
        auto presets = new QGridLayout;
        presets->setSpacing(6);
        for (int i = 0; i < service.presetAmounts.size(); ++i) {
            const Money amount = service.presetAmounts.at(i);
            auto button = new QPushButton(AguaraMoney::format(amount));
            button->setObjectName(QStringLiteral("serviceAmount_%1").arg(amount));
            button->setAutoDefault(false);
            button->setFocusPolicy(Qt::NoFocus);
            connect(button, &QPushButton::clicked, this, [this, amount]() {
                amountEdit->setText(AguaraMoney::format(amount));
                amountEdit->setFocus();
            });
            presets->addWidget(button, i / 4, i % 4);
        }
        form->addRow(QString(), presets);
    }

    feeLabel = new QLabel;
    feeLabel->setObjectName(QStringLiteral("serviceFeeText"));
    if (service.feeEditable) {
        feeEdit = new QLineEdit;
        feeEdit->setObjectName(QStringLiteral("serviceFee"));
        feeEdit->setAlignment(Qt::AlignRight);
        if (existing) {
            feeEdit->setText(AguaraMoney::format(existing->fee));
            feeTouched = true;
        }
        auto feeRow = new QHBoxLayout;
        feeRow->setSpacing(10);
        feeRow->addWidget(feeEdit, 1);
        feeRow->addWidget(feeLabel);
        form->addRow(tr("Cargo al cliente:"), feeRow);
        order << feeEdit;
        connect(feeEdit, &QLineEdit::textEdited, this, [this]() { feeTouched = true; update(); });
    } else {
        form->addRow(tr("Cargo al cliente:"), feeLabel);
    }
    layout->addLayout(form);

    summary = new QLabel;
    summary->setObjectName(QStringLiteral("serviceSummary"));
    summary->setStyleSheet(QStringLiteral("font-size: 15pt; font-weight: 600;"));
    summary->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(summary);
    error = AguaraForm::errorLabel(QStringLiteral("serviceError"));
    layout->addWidget(error);
    layout->addWidget(acceptCancel(this, existing ? tr("Guardar") : tr("Agregar a la venta")));
    setMinimumWidth(480);

    for (QLineEdit *edit : qAsConst(order))
        edit->installEventFilter(this);
    connect(amountEdit, &QLineEdit::textChanged, this, &ServiceFormDialog::update);
    update();
    order.first()->setFocus();
}

/// Enter goes on: the next field, and the last one adds the service.
bool ServiceFormDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress)
        return QDialog::eventFilter(watched, event);
    const int key = static_cast<QKeyEvent *>(event)->key();
    if (key != Qt::Key_Return && key != Qt::Key_Enter)
        return QDialog::eventFilter(watched, event);
    const int at = order.indexOf(qobject_cast<QLineEdit *>(watched));
    if (at >= 0 && at + 1 < order.size())
        order.at(at + 1)->setFocus();
    else
        accept();
    return true;
}

bool ServiceFormDialog::readAmount(Money *amount) const
{
    return AguaraMoney::parse(amountEdit->text(), amount);
}

bool ServiceFormDialog::readFee(Money amount, Money *fee) const
{
    if (!feeEdit || feeEdit->text().trimmed().isEmpty()) {
        *fee = AguaraService::fee(service, amount);
        return true;
    }
    return AguaraMoney::parse(feeEdit->text(), fee) && *fee >= 0;
}

void ServiceFormDialog::update()
{
    Money amount = 0;
    if (!readAmount(&amount) || amount < 0)
        amount = 0;
    const Money proposed = AguaraService::fee(service, amount);
    if (feeEdit && !feeTouched) {
        feeEdit->setText(proposed != 0 ? AguaraMoney::format(proposed) : QString());
        feeLabel->setText(tr("propuesto: %1").arg(AguaraService::describeFee(service)));
    }
    Money fee = proposed;
    if (!readFee(amount, &fee))
        fee = 0;
    if (!feeEdit)
        feeLabel->setText(fee != 0 ? QStringLiteral("%1  (%2)").arg(AguaraMoney::formatWithSymbol(fee),
                                                                    AguaraService::describeFee(service))
                                   : AguaraService::describeFee(service));
    if (amount <= 0)
        summary->clear();
    else if (service.withdrawal)
        summary->setText(tr("Con tarjeta: %1; en efectivo: %2").arg(AguaraMoney::formatWithSymbol(amount + fee),
                                                                    AguaraMoney::formatWithSymbol(amount)));
    else if (service.payout)
        summary->setText(tr("Entregar al cliente: %1").arg(AguaraMoney::formatWithSymbol(amount - fee)));
    else
        summary->setText(tr("El cliente paga: %1").arg(AguaraMoney::formatWithSymbol(amount + fee)));
    error->hide();
}

void ServiceFormDialog::accept()
{
    QList<ServiceDatum> data;
    for (int i = 0; i < service.fields.size(); ++i) {
        const ServiceField &field = service.fields.at(i);
        const QString value = AguaraService::normalize(field, values.at(i)->text());
        const QString problem = AguaraService::checkField(field, value);
        if (!problem.isEmpty()) {
            AguaraForm::showError(error, problem, values.at(i));
            return;
        }
        QLineEdit *repeat = repeats.at(i);
        if (repeat && AguaraService::normalize(field, repeat->text()) != value) {
            repeat->clear();
            AguaraForm::showError(error, tr("No coinciden las dos veces que escribió %1: escríbalo otra vez.")
                                             .arg(field.name.toLower()), repeat);
            return;
        }
        data << ServiceDatum{ field.name, value };
    }
    Money amount = 0;
    if (!readAmount(&amount)) {
        AguaraForm::showError(error, tr("Escriba el monto."), amountEdit);
        return;
    }
    const QString problem = AguaraService::checkAmount(service, amount);
    if (!problem.isEmpty()) {
        AguaraForm::showError(error, problem, amountEdit);
        return;
    }
    Money fee = 0;
    if (!readFee(amount, &fee)) {
        AguaraForm::showError(error, tr("El cargo no es válido."), feeEdit);
        return;
    }
    if (service.payout && fee >= amount) {
        AguaraForm::showError(error, tr("El cargo no puede llegar al monto que se entrega."), feeEdit ? feeEdit : amountEdit);
        return;
    }
    result = AguaraService::charge(service, amount, fee, data);
    QDialog::accept();
}

// --- PayoutDialog ------------------------------------------------------------

PayoutDialog::PayoutDialog(Money exact, Money handOut, QWidget *parent) : QDialog(parent)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Entregar al cliente"),
                                       tr("La venta entrega dinero: los servicios pagados superan lo que compra. "
                                          "Cuente el efectivo y entrégueselo."));
    auto total = new QLabel(AguaraMoney::formatWithSymbol(handOut));
    total->setObjectName(QStringLiteral("payoutTotal"));
    total->setStyleSheet(QStringLiteral("font-size: 26pt; font-weight: 600;"));
    total->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(total);
    if (exact != handOut) {
        auto rounded = new QLabel(tr("Exacto %1, redondeado para pagar en efectivo").arg(AguaraMoney::formatWithSymbol(exact)));
        rounded->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        AguaraStyle::setRole(rounded, AguaraStyle::Muted);
        layout->addWidget(rounded);
    }
    layout->addWidget(acceptCancel(this, tr("Entregado")));
    setMinimumWidth(420);
}
