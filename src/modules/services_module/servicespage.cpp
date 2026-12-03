#include "servicespage.h"
#include "servicedialog.h"
#include "balancetabs.h"

#include <formcheck.h>
#include <livesearch.h>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

enum Column { ColumnName, ColumnCategory, ColumnWay, ColumnFee, ColumnCommission, ColumnAccount, ColumnState, ColumnCount };

} // namespace

ServicesPage::ServicesPage(ServiceCatalog *services, UserService *users, ReportService *reports, ProductService *products,
                           MeterService *meters, QWidget *parent)
    : AguaraWidget(parent), services(services), users(users)
{
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto header = new QWidget;
    AguaraStyle::setRole(header, AguaraStyle::PageHeader);
    header->setAttribute(Qt::WA_StyledBackground);
    auto headerRow = new QHBoxLayout(header);
    headerRow->setContentsMargins(24, 14, 24, 14);
    auto title = new QLabel(tr("Servicios"));
    AguaraStyle::setRole(title, AguaraStyle::Title);
    headerRow->addWidget(title, 1);
    auto addButton = new QPushButton(tr("Nuevo servicio"));
    addButton->setObjectName(QStringLiteral("serviceAdd"));
    AguaraStyle::setRole(addButton, AguaraStyle::Primary);
    headerRow->addWidget(addButton);
    layout->addWidget(header);

    auto outer = new QVBoxLayout;
    outer->setContentsMargins(24, 12, 24, 16);
    tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("serviceTabs"));
    outer->addWidget(tabs);
    auto servicesTab = new QWidget;
    auto body = new QVBoxLayout(servicesTab);
    body->setContentsMargins(0, 12, 0, 0);
    body->setSpacing(10);
    auto hint = new QLabel(tr("La caja los vende con F9: primero el tipo, después el servicio y sus datos. "
                              "El dinero cobrado o entregado es del proveedor; el cargo y la comisión, de la tienda."));
    hint->setWordWrap(true);
    AguaraStyle::setRole(hint, AguaraStyle::Muted);
    body->addWidget(hint);
    auto top = new QHBoxLayout;
    search = new QLineEdit;
    search->setObjectName(QStringLiteral("serviceSearch"));
    search->setPlaceholderText(tr("Nombre o tipo del servicio"));
    AguaraStyle::searchField(search);
    top->addWidget(search, 1);
    inactive = new QCheckBox(tr("Ver los dados de baja"));
    inactive->setObjectName(QStringLiteral("serviceInactive"));
    top->addWidget(inactive);
    body->addLayout(top);

    table = new QTableWidget(0, ColumnCount);
    table->setObjectName(QStringLiteral("serviceTable"));
    table->setHorizontalHeaderLabels({ tr("Nombre"), tr("Tipo"), tr("Dinero"), tr("Cargo al cliente"), tr("Comisión"),
                                       tr("Saldo que usa"), tr("Estado") });
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setSectionResizeMode(ColumnName, QHeaderView::Stretch);
    table->setColumnWidth(ColumnCategory, 150);
    table->setColumnWidth(ColumnWay, 130);
    table->setColumnWidth(ColumnFee, 160);
    table->setColumnWidth(ColumnCommission, 160);
    table->setColumnWidth(ColumnAccount, 170);
    table->setColumnWidth(ColumnState, 90);
    body->addWidget(table, 1);

    problem = new QLabel;
    problem->setObjectName(QStringLiteral("serviceProblem"));
    problem->setWordWrap(true);
    AguaraStyle::setRole(problem, AguaraStyle::Error);
    problem->hide();
    body->addWidget(problem);

    auto bottom = new QHBoxLayout;
    auto edit = new QPushButton(tr("Modificar"));
    edit->setObjectName(QStringLiteral("serviceEdit"));
    bottom->addWidget(edit);
    auto copy = new QPushButton(tr("Duplicar"));
    copy->setObjectName(QStringLiteral("serviceCopy"));
    copy->setToolTip(tr("Un servicio nuevo con los mismos datos: otra empresa del mismo tipo"));
    bottom->addWidget(copy);
    auto toggle = new QPushButton(tr("Dar de baja o reactivar"));
    toggle->setObjectName(QStringLiteral("serviceToggle"));
    bottom->addWidget(toggle);
    bottom->addStretch();
    body->addLayout(bottom);
    tabs->addTab(servicesTab, tr("Servicios"));
    accounts = new AccountsTab(services, users, reports);
    tabs->addTab(accounts, tr("Saldos de proveedores"));
    if (meters) {
        counters = new MetersTab(meters, products, users, reports);
        tabs->addTab(counters, tr("Contadores"));
    }
    layout->addLayout(outer, 1);
    connect(tabs, &QTabWidget::currentChanged, this, [this, addButton](int index) {
        addButton->setVisible(index == 0);
        if (tabs->widget(index) == accounts)
            accounts->reload();
        else if (counters && tabs->widget(index) == counters)
            counters->reload();
    });

    connect(search, &QLineEdit::textChanged, this, [this](const QString &text) { AguaraSearch::filterTable(table, text); });
    connect(inactive, &QCheckBox::toggled, this, &ServicesPage::reload);
    connect(addButton, &QPushButton::clicked, this, &ServicesPage::add);
    connect(edit, &QPushButton::clicked, this, &ServicesPage::editSelected);
    connect(copy, &QPushButton::clicked, this, &ServicesPage::copySelected);
    connect(toggle, &QPushButton::clicked, this, &ServicesPage::toggleSelected);
    connect(table, &QTableWidget::cellDoubleClicked, this, &ServicesPage::editSelected);
    reload();
}

void ServicesPage::showEvent(QShowEvent *event)
{
    AguaraWidget::showEvent(event);
    reload();
    accounts->reload();
    if (counters)
        counters->reload();
    search->setFocus();
}

void ServicesPage::reload()
{
    const qint64 keep = selected() ? selected()->id : 0;
    list = services->services(inactive->isChecked());
    const QList<ProviderAccount> accountList = services->accounts(true);
    table->setRowCount(list.size());
    int current = list.isEmpty() ? -1 : 0;
    for (int row = 0; row < list.size(); ++row) {
        const ServiceInfo &s = list.at(row);
        table->setItem(row, ColumnName, new QTableWidgetItem(s.name));
        table->setItem(row, ColumnCategory, new QTableWidgetItem(s.category));
        table->setItem(row, ColumnWay, new QTableWidgetItem(s.withdrawal ? tr("Extracción") : s.payout ? tr("Se entrega")
                                                                                                   : tr("Se cobra")));
        QString fee = AguaraService::describeFee(s);
        if (s.feeEditable)
            fee += tr(", a mano");
        table->setItem(row, ColumnFee, new QTableWidgetItem(fee));
        table->setItem(row, ColumnCommission, new QTableWidgetItem(AguaraService::describeCommission(s)));
        QString account;
        for (const ProviderAccount &a : accountList) {
            if (a.id == s.accountId)
                account = a.name;
        }
        table->setItem(row, ColumnAccount, new QTableWidgetItem(account));
        table->setItem(row, ColumnState, new QTableWidgetItem(s.active ? tr("En uso") : tr("De baja")));
        if (s.id == keep)
            current = row;
    }
    if (current >= 0)
        table->selectRow(current);
    AguaraSearch::filterTable(table, search->text());
}

const ServiceInfo *ServicesPage::selected() const
{
    const int row = table->currentRow();
    return row >= 0 && row < list.size() ? &list.at(row) : nullptr;
}

void ServicesPage::add()
{
    if (!users->authorize(QStringLiteral("servicios.editar"), tr("Crear un servicio"), this))
        return;
    if (ServiceDialog(services, ServiceInfo(), this).exec() == QDialog::Accepted)
        reload();
}

void ServicesPage::editSelected()
{
    if (!selected())
        return;
    const ServiceInfo s = *selected();
    if (!users->authorize(QStringLiteral("servicios.editar"), tr("Modificar el servicio %1").arg(s.name), this))
        return;
    if (ServiceDialog(services, s, this).exec() == QDialog::Accepted)
        reload();
}

void ServicesPage::copySelected()
{
    if (!selected())
        return;
    ServiceInfo copy = *selected();
    if (!users->authorize(QStringLiteral("servicios.editar"), tr("Duplicar el servicio %1").arg(copy.name), this))
        return;
    copy.id = 0;
    copy.active = true;
    copy.name = tr("%1 (copia)").arg(copy.name);
    if (ServiceDialog(services, copy, this).exec() == QDialog::Accepted)
        reload();
}

void ServicesPage::toggleSelected()
{
    if (!selected())
        return;
    const ServiceInfo s = *selected();
    if (s.active && !AguaraForm::confirmRemoval(this, tr("Dar de baja"),
            tr("La caja deja de ofrecer %1. Las ventas hechas no cambian, y se puede reactivar.").arg(s.name),
            tr("Dar de baja")))
        return;
    if (!users->authorize(QStringLiteral("servicios.editar"),
                          (s.active ? tr("Dar de baja el servicio %1") : tr("Reactivar el servicio %1")).arg(s.name), this))
        return;
    const bool done = services->setServiceActive(s.id, !s.active);
    problem->setVisible(!done);
    problem->setText(services->lastError());
    reload();
}
