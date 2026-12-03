#ifndef STORESETTINGSDIALOG_H
#define STORESETTINGSDIALOG_H

#include <printservice.h>

#include <QDialog>

QT_BEGIN_NAMESPACE
class QLabel;
class QLineEdit;
class QPlainTextEdit;
QT_END_NAMESPACE

/// Preferencias > Datos del comercio: what heads the tickets, shared by every
/// register. What only a factura needs is in Facturación.
class StoreSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit StoreSettingsDialog(PrintService *print, QWidget *parent = nullptr);

    void accept() override;

private:
    void refuse(QLineEdit *field, const QString &text);

    PrintService *print;
    QLineEdit *storeName;
    QLineEdit *ruc;
    QLineEdit *address;
    QLineEdit *phone;
    QPlainTextEdit *footer;
    QLabel *status;
};

#endif // STORESETTINGSDIALOG_H
