#include "walletdialog.h"
#include "responsecodes.h"
#include "../lib/socket/socket.h"
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

WalletDialog::WalletDialog(int sockfd, QWidget *parent) : QDialog(parent), sockfd(sockfd)
{
    setWindowTitle("MovieGo Wallet");
    resize(650, 410);
    auto *layout = new QVBoxLayout(this);
    balanceLabel = new QLabel(this);
    statusLabel = new QLabel(this);
    auto *note = new QLabel("Simulated wallet. Ask an administrator to add funds.", this);
    note->setWordWrap(true);
    layout->addWidget(balanceLabel);
    layout->addWidget(note);

    table = new QTableWidget(0, 4, this);
    table->setHorizontalHeaderLabels({"Transaction", "Amount (VND)", "Booking", "Date"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    layout->addWidget(table);
    layout->addWidget(statusLabel);
    auto *buttons = new QHBoxLayout;
    auto *withdrawButton = new QPushButton("Withdraw", this);
    auto *refreshButton = new QPushButton("Latest transactions", this);
    olderButton = new QPushButton("Older transactions", this);
    auto *closeButton = new QPushButton("Close", this);
    buttons->addWidget(withdrawButton);
    buttons->addWidget(refreshButton);
    buttons->addWidget(olderButton);
    buttons->addStretch();
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    connect(withdrawButton, &QPushButton::clicked, this, &WalletDialog::withdraw);
    connect(refreshButton, &QPushButton::clicked, this, &WalletDialog::refresh);
    connect(olderButton, &QPushButton::clicked, this, [this] { loadPayments(lastId); });
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    refresh();
}

void WalletDialog::refresh()
{
    MovieResponse reply;
    const int code = sendMessage(sockfd, "WALLET_BALANCE") < 0 ? -1 : receive_response(sockfd, &reply);
    const char *line = code == WALLET_BALANCE_SUCCESS ? next_response_line(&reply) : nullptr;
    const QString balance = line ? QString::fromUtf8(line) : QString();
    balanceLabel->setText(balance.startsWith("BALANCE|")
        ? "Balance: " + balance.mid(8) + " VND" : "Balance unavailable");
    loadPayments();
}

void WalletDialog::loadPayments(const QString &before)
{
    const QByteArray command = before.isEmpty() ? QByteArray("VIEW_PAYMENTS")
        : QByteArray("VIEW_PAYMENTS\r\n") + before.toUtf8();
    MovieResponse reply;
    const int code = sendMessage(sockfd, command.constData()) < 0 ? -1 : receive_response(sockfd, &reply);
    if (code != VIEW_PAYMENTS_SUCCESS) {
        statusLabel->setText("Could not load transactions. Try refreshing.");
        return;
    }
    table->setRowCount(0);
    lastId.clear();
    while (const char *line = next_response_line(&reply)) {
        const auto fields = QString::fromUtf8(line).split('|');
        if (fields.size() != 6 || fields[0] != "TX") continue;
        lastId = fields[1];
        const int row = table->rowCount();
        table->insertRow(row);
        for (int column = 0; column < 4; ++column) {
            const QString value = column == 2 && fields[4] == "0" ? QString("—") : fields[column + 2];
            table->setItem(row, column, new QTableWidgetItem(value));
        }
    }
    olderButton->setEnabled(table->rowCount() == 100);
    statusLabel->setText(table->rowCount() ? QString() : "No transactions to display.");
}

void WalletDialog::withdraw()
{
    bool accepted = false;
    const auto amount = QInputDialog::getText(this, "Withdraw simulated funds", "Amount (VND)",
                                             QLineEdit::Normal, {}, &accepted).trimmed();
    if (!accepted || amount.isEmpty()) return;
    if (QMessageBox::question(this, "Confirm Withdrawal",
        QString("Remove %1 VND from your simulated wallet?").arg(amount)) != QMessageBox::Yes) return;
    const auto message = QByteArray("WALLET_WITHDRAW\r\n") + amount.toUtf8();
    const int code = sendMessage(sockfd, message.constData()) < 0 ? -1 : recvResult(sockfd);
    if (code == WALLET_WITHDRAW_SUCCESS) {
        refresh();
        statusLabel->setText("Withdrawal recorded.");
    } else if (!showQtResponseCodeMessage(this, code)) {
        statusLabel->setText("Could not confirm withdrawal. Refresh the wallet before trying again.");
    }
}
