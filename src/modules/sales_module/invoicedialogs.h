#ifndef INVOICEDIALOGS_H
#define INVOICEDIALOGS_H

#include <customerservice.h>
#include <salesservice.h>
#include <userservice.h>

#include <QDialog>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
QT_END_NAMESPACE

/// The cashier asks: ticket or factura? Enter or T is the ticket; F the
/// factura, and then who it's for: the RUC or CI and the name, or "Sin Nombre".
/// A customer already on the sale fills it in.
class DocumentDialog : public QDialog
{
    Q_OBJECT
public:
    /// `warning`: about the timbrado running out, shown with the factura.
    DocumentDialog(CustomerService *customers, UserService *users, bool online, const SaleDraft &draft,
                   const QString &warning, QWidget *parent);

    /// After accepting.
    bool invoice() const { return wantsInvoice; }
    qint64 customerId() const { return foundId; }
    QString customerName() const;
    QString customerDocument() const;

    void accept() override;

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void chooseTicket();
    void chooseInvoice();
    void back();
    void lookUp();
    void anonymous();

    CustomerService *customers;
    UserService *users;
    bool online;
    bool wantsInvoice = false;
    qint64 foundId = 0;
    QStackedWidget *pages;
    QPushButton *ticketButton;
    QPushButton *invoiceButton;
    QLineEdit *document;
    QLineEdit *name;
    QLabel *found;
    QCheckBox *saveCustomer;
    QLabel *error;
};

#endif // INVOICEDIALOGS_H
