#ifndef RESPONSECODES_H
#define RESPONSECODES_H

#include <QMessageBox>
#include <QWidget>

#include "../lib/resultCodes.h"

// Message strings
#define LOGIN_FAIL_MESSAGE "Your username or password is incorrect!"
#define LOGIN_ALREADY_MESSAGE "Your account is being used in another address!"
#define REGISTER_SUCCESS_MESSAGE "You have registered successfully!"
#define REGISTER_FAIL_MESSAGE "Username has been existed!"
#define CHANGE_PASSWORD_SUCCESS_MESSAGE "Changed password successfully!"
#define CHANGE_PASSWORD_FAIL_MESSAGE "Changed password failed!"

inline bool showQtResponseCodeMessage(QWidget *parent, int result)
{
    switch (result) {
    case RESPONSE_TOO_LARGE:
        QMessageBox::warning(parent, "Response Too Large",
                             "The server response is too large to display.");
        return true;
    case SERVER_BUSY:
        QMessageBox::warning(parent, "Server Busy",
                             "The server is busy. Please try again shortly.");
        return true;
    case SEAT_TAKEN:
        QMessageBox::warning(parent, "Seat Unavailable",
                             "At least one seat is no longer available.");
        return true;
    case PAY_ALREADY_DONE:
        QMessageBox::information(parent, "Booking Paid", "This booking has already been paid.");
        return true;
    case BOOKING_EXPIRED:
        QMessageBox::warning(parent, "Booking Expired", "This booking expired or was cancelled.");
        return true;
    case NOT_ENOUGH_BALANCE:
        QMessageBox::warning(parent, "Insufficient Balance", "Your wallet balance is too low.");
        return true;
    case BOOKING_NOT_FOUND:
        QMessageBox::warning(parent, "Booking Not Found", "The server could not find this booking.");
        return true;
    case INVALID_SEAT_LIST:
        QMessageBox::warning(parent, "Invalid Seats", "Refresh the seat list and select your seats again.");
        return true;
    case BOOKING_NOT_PENDING:
        QMessageBox::warning(parent, "Booking Closed", "This booking is no longer pending.");
        return true;
    case INVALID_WALLET_AMOUNT:
        QMessageBox::warning(parent, "Invalid Amount", "Enter a positive amount with at most two decimal places.");
        return true;
    case WALLET_TOPUP_REJECTED:
        QMessageBox::warning(parent, "Top-up Rejected", "Check the customer account and wallet limit.");
        return true;
    case REFUND_NOT_ALLOWED:
        QMessageBox::warning(parent, "Refund Unavailable",
                             "Only paid wallet bookings can be refunded, at least two hours before the showtime.");
        return true;
    case TOO_MANY_PENDING_BOOKINGS:
        QMessageBox::warning(parent, "Too Many Pending Bookings",
                             "You have reached the maximum number of active pending holds. Pay or cancel an existing booking first.");
        return true;
    default:
        return false;
    }
}

#endif // RESPONSECODES_H
