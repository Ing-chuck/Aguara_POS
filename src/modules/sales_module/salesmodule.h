#ifndef SALESMODULE_H
#define SALESMODULE_H

#include <interfaces.h>

#include <QHash>

class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTableWidget;

/// The checkout screen. Everything can be done from the keyboard, and nothing
/// that can happen while scanning opens a dialog: a dialog would swallow the
/// next code.
class SalesModule : public AguaraWidget
{
    Q_OBJECT

public:
    SalesModule(ProductService *products, InventoryService *inventory, UserService *users,
                CashService *cash, SalesService *sales, PrintService *print, CustomerService *customers,
                ReturnService *returns, PromotionService *promotions, ServiceCatalog *services,
                InvoiceService *invoices, MeterService *meters, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *buildClosedPage();
    QWidget *buildSalePage();
    QPushButton *addKeyButton(const QString &text, const char *name, void (SalesModule::*action)());
    void buildCashMenu(QPushButton *button);

    void refreshSession();
    void renderSale();
    void refreshConnection();
    bool mayStartSomething();
    /// Ticket or factura: asks only if this register has a timbrado today.
    /// false: the cashier went back to the sale.
    bool chooseDocument();
    /// "Venta 001-000012" or "Factura 001-001-0000123".
    static QString chargedName(const std::optional<SaleRecord> &record);
    void say(const char *role, const QString &text);
    void complain(const QString &text);
    int currentLine() const;

    // ringing up
    void submitEntry();
    void addScan(const ScanResult &scan, bool explicitQuantity, Quantity quantity);
    /// An article with an expired lot: the cashier looks at the unit, and may write
    /// off part of `quantity`, into *discarded. false: a write-off failed.
    bool expiryCheck(const Product &article, Quantity quantity, Quantity *discarded);
    /// The line's best promotion for its quantity today. A cashier's discount
    /// gives way if the two together would pass the line.
    void applyPromotion(SaleLine &line);
    void searchArticle();
    /// A top-up, a bill, a giro: its type, then what it asks for.
    void addService();
    void editService(int row);
    void changeQuantity();
    void removeLine();
    void discountLine();
    void discountSale();
    bool mayDiscount(Money discount, Money base, const QString &what);
    void holdSale();
    void recallSale();
    void cancelSale();
    void charge();
    void chooseCustomer();

    // the register
    void openRegister();
    void closeRegister();
    void cashMovement();
    void transferCash();
    void payProvider();
    void receiveAccountPayment();
    void checkControls();
    void configureCategories();
    /// The lines' balances and the counters, at closing or whenever.
    void runControls(qint64 sessionId);
    /// After a sale: a line it used that fell below its minimum.
    void warnLowBalances(const SaleDraft &sold);
    void openDrawer();
    void returnSale();
    void configureMethods();
    void showSessionSales();
    void showSessions();
    void showPending();
    void renameRegister();

    ProductService *products;
    InventoryService *inventory;
    UserService *users;
    CashService *cash;
    SalesService *sales;
    PrintService *print;
    CustomerService *customers;
    ReturnService *returns;
    PromotionService *promotions;
    ServiceCatalog *services;
    InvoiceService *invoices;
    MeterService *meters;

    SaleDraft draft;
    QHash<QString, QList<Promotion>> offers;    // by article: what an outage still knows
    bool sessionOpen = false;

    QLabel *subtitle = nullptr;
    QPushButton *cashButton = nullptr;
    QStackedWidget *pages = nullptr;
    QLabel *closedTitle = nullptr;
    QLabel *closedText = nullptr;
    QPushButton *closedButton = nullptr;
    QLineEdit *entry = nullptr;
    QTableWidget *table = nullptr;
    QLabel *message = nullptr;
    QLabel *connectionBanner = nullptr;
    QLabel *totalHeading = nullptr;
    QLabel *totalLabel = nullptr;
    QLabel *subtotalLabel = nullptr;
    QLabel *discountLabel = nullptr;
    QLabel *vatLabel = nullptr;
    QLabel *countLabel = nullptr;
    QLabel *customerLabel = nullptr;
    QLabel *lastChange = nullptr;
    QPushButton *recallButton = nullptr;
};
#endif // SALESMODULE_H
