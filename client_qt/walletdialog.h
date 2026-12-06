#ifndef MOVIEGO_WALLETDIALOG_H
#define MOVIEGO_WALLETDIALOG_H

#include <QDialog>

class QLabel;
class QPushButton;
class QTableWidget;

class WalletDialog : public QDialog {
public:
    explicit WalletDialog(int sockfd, QWidget *parent = nullptr);

private:
    void refresh();
    void loadPayments(const QString &before = {});
    void withdraw();

    int sockfd;
    QLabel *balanceLabel;
    QLabel *statusLabel;
    QTableWidget *table;
    QPushButton *olderButton;
    QString lastId;
};

#endif
