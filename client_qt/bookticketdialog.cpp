#include "bookticketdialog.h"
#include "responsecodes.h"
#include <QByteArray>
#include <QFutureWatcher>
#include <QScopedValueRollback>
#include <QTimer>
#include <QtConcurrentRun>
#include <utility>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QMessageBox>

#include "../lib/socket/socket.h"

namespace {
constexpr int MaxSeats = 10;
constexpr qint64 HoldDurationMs = 10 * 60 * 1000;
using Response = std::pair<int, QStringList>;

void setSeatState(QPushButton *button, const QString &state)
{
    QString color = "#d1d5db";
    if (state == "AVAILABLE") color = "#ffffff";
    else if (state == "HELD") color = "#facc15";
    else if (state == "BOOKED") color = "#ef4444";
    else if (state == "SELECTED") color = "#93c5fd";

    button->setProperty("seatState", state);
    button->setEnabled(state == "AVAILABLE" || state == "SELECTED");
    button->setStyleSheet("background-color: " + color + "; color: #111827;");
    const QString description = button->property("seatLabel").toString() + " · " + state;
    button->setToolTip(description);
    button->setAccessibleName(description);
}

QStringList bookingFields(const QStringList &lines, int count, const QString &status)
{
    if (lines.size() != 1) return {};
    const QStringList fields = lines.first().split('|');
    if (fields.size() != count || fields[0] != "BOOKING" || fields[2] != status) return {};
    bool validId = false;
    if (fields[1].toInt(&validId) <= 0 || !validId) return {};
    for (const QString &field : fields) {
        if (field.isEmpty()) return {};
    }
    return fields;
}
}

BookTicketDialog::BookTicketDialog(int sockfd, QWidget *parent)
    : QDialog(parent), sockfd(sockfd)
{
    setWindowTitle("Book Ticket");
    setMinimumSize(600, 500);
    setupUI();
    loadFilms();
}

void BookTicketDialog::reject()
{
    if (!requestInProgress) QDialog::reject();
}

void BookTicketDialog::setupUI()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    
    stackedWidget = new QStackedWidget(this);
    
    // ========== STEP 1: SELECT FILM ==========
    filmPage = new QWidget();
    QVBoxLayout *filmLayout = new QVBoxLayout(filmPage);
    
    QLabel *filmLabel = new QLabel("Step 1: Select a Film", filmPage);
    filmLabel->setStyleSheet("font-size: 16px; font-weight: bold; margin-bottom: 10px;");
    filmLabel->setAlignment(Qt::AlignCenter);
    
    filmListWidget = new QListWidget(filmPage);
    selectFilmBtn = new QPushButton("Next →", filmPage);
    selectFilmBtn->setMinimumHeight(40);
    
    filmLayout->addWidget(filmLabel);
    filmLayout->addWidget(filmListWidget);
    filmLayout->addWidget(selectFilmBtn);
    
    // ========== STEP 2: SELECT CINEMA ==========
    cinemaPage = new QWidget();
    QVBoxLayout *cinemaLayout = new QVBoxLayout(cinemaPage);
    
    QLabel *cinemaLabel = new QLabel("Step 2: Select a Cinema", cinemaPage);
    cinemaLabel->setStyleSheet("font-size: 16px; font-weight: bold; margin-bottom: 10px;");
    cinemaLabel->setAlignment(Qt::AlignCenter);
    
    cinemaListWidget = new QListWidget(cinemaPage);
    
    QHBoxLayout *cinemaBtnLayout = new QHBoxLayout();
    backFromCinemaBtn = new QPushButton("← Back", cinemaPage);
    selectCinemaBtn = new QPushButton("Next →", cinemaPage);
    backFromCinemaBtn->setMinimumHeight(40);
    selectCinemaBtn->setMinimumHeight(40);
    cinemaBtnLayout->addWidget(backFromCinemaBtn);
    cinemaBtnLayout->addWidget(selectCinemaBtn);
    
    cinemaLayout->addWidget(cinemaLabel);
    cinemaLayout->addWidget(cinemaListWidget);
    cinemaLayout->addLayout(cinemaBtnLayout);
    
    // ========== STEP 3: SELECT SHOWTIME ==========
    showtimePage = new QWidget();
    QVBoxLayout *showtimeLayout = new QVBoxLayout(showtimePage);
    
    QLabel *showtimeLabel = new QLabel("Step 3: Select a Showtime", showtimePage);
    showtimeLabel->setStyleSheet("font-size: 16px; font-weight: bold; margin-bottom: 10px;");
    showtimeLabel->setAlignment(Qt::AlignCenter);
    
    showtimeListWidget = new QListWidget(showtimePage);
    
    QHBoxLayout *showtimeBtnLayout = new QHBoxLayout();
    backFromShowtimeBtn = new QPushButton("← Back", showtimePage);
    selectShowtimeBtn = new QPushButton("Next →", showtimePage);
    backFromShowtimeBtn->setMinimumHeight(40);
    selectShowtimeBtn->setMinimumHeight(40);
    showtimeBtnLayout->addWidget(backFromShowtimeBtn);
    showtimeBtnLayout->addWidget(selectShowtimeBtn);
    
    showtimeLayout->addWidget(showtimeLabel);
    showtimeLayout->addWidget(showtimeListWidget);
    showtimeLayout->addLayout(showtimeBtnLayout);
    
    // ========== STEP 4: SELECT SEAT ==========
    seatPage = new QWidget();
    QVBoxLayout *seatLayout = new QVBoxLayout(seatPage);
    
    QLabel *seatLabel = new QLabel("Step 4: Select Seats", seatPage);
    seatLabel->setStyleSheet("font-size: 16px; font-weight: bold; margin-bottom: 10px;");
    seatLabel->setAlignment(Qt::AlignCenter);
    
    auto *seatScroll = new QScrollArea(seatPage);
    auto *seatGrid = new QWidget;
    seatGridLayout = new QGridLayout(seatGrid);
    seatGridLayout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    seatScroll->setWidget(seatGrid);
    seatScroll->setWidgetResizable(true);

    selectedSeatsLabel = new QLabel("Selected seats: none", seatPage);
    selectedSeatsLabel->setAlignment(Qt::AlignCenter);
    
    QHBoxLayout *seatBtnLayout = new QHBoxLayout();
    backFromSeatBtn = new QPushButton("← Back", seatPage);
    selectSeatBtn = new QPushButton("Hold Seats", seatPage);
    backFromSeatBtn->setMinimumHeight(40);
    selectSeatBtn->setMinimumHeight(40);
    selectSeatBtn->setStyleSheet("background-color: #4CAF50; color: white; font-weight: bold;");
    seatBtnLayout->addWidget(backFromSeatBtn);
    seatBtnLayout->addWidget(selectSeatBtn);
    
    seatLayout->addWidget(seatLabel);
    seatLayout->addWidget(seatScroll, 1);
    auto *legend = new QLabel("White: Available   Yellow: Held   Red: Booked   Blue: Selected", seatPage);
    legend->setWordWrap(true);
    seatLayout->addWidget(legend);
    seatStatusLabel = new QLabel(seatPage);
    seatStatusLabel->setWordWrap(true);
    seatStatusLabel->setTextFormat(Qt::PlainText);
    seatLayout->addWidget(seatStatusLabel);
    seatLayout->addWidget(selectedSeatsLabel);
    seatLayout->addLayout(seatBtnLayout);
    
    bookingPage = new QWidget();
    auto *bookingLayout = new QVBoxLayout(bookingPage);
    bookingLabel = new QLabel(bookingPage);
    bookingLabel->setTextFormat(Qt::PlainText);
    bookingLabel->setWordWrap(true);
    walletBalanceLabel = new QLabel(bookingPage);
    countdownLabel = new QLabel(bookingPage);
    countdownLabel->setAlignment(Qt::AlignCenter);
    countdownLabel->setStyleSheet("font-size: 24px; font-weight: bold;");
    auto *payBtn = new QPushButton("Pay Booking", bookingPage);
    auto *cancelBtn = new QPushButton("Cancel Booking", bookingPage);
    bookingLayout->addWidget(bookingLabel);
    bookingLayout->addWidget(walletBalanceLabel);
    bookingLayout->addWidget(countdownLabel);
    bookingLayout->addWidget(payBtn);
    bookingLayout->addWidget(cancelBtn);
    connect(payBtn, &QPushButton::clicked, this, [this] { resolveBooking(true); });
    connect(cancelBtn, &QPushButton::clicked, this, [this] { resolveBooking(false); });
    countdownTimer = new QTimer(this);
    countdownTimer->setInterval(1000);
    connect(countdownTimer, &QTimer::timeout, this, &BookTicketDialog::updateCountdown);
    updateSelectedSeatsLabel();

    // Add pages to stacked widget
    stackedWidget->addWidget(filmPage);
    stackedWidget->addWidget(cinemaPage);
    stackedWidget->addWidget(showtimePage);
    stackedWidget->addWidget(seatPage);
    stackedWidget->addWidget(bookingPage);
    
    mainLayout->addWidget(stackedWidget);
    
    // Connect signals
    connect(selectFilmBtn, &QPushButton::clicked, this, &BookTicketDialog::onSelectFilm);
    connect(backFromCinemaBtn, &QPushButton::clicked, this, &BookTicketDialog::onBackToStart);
    connect(selectCinemaBtn, &QPushButton::clicked, this, &BookTicketDialog::onSelectCinema);
    connect(backFromShowtimeBtn, &QPushButton::clicked, [this]() { stackedWidget->setCurrentWidget(cinemaPage); });
    connect(selectShowtimeBtn, &QPushButton::clicked, this, &BookTicketDialog::onSelectShowtime);
    connect(backFromSeatBtn, &QPushButton::clicked, [this]() { stackedWidget->setCurrentWidget(showtimePage); });
    connect(selectSeatBtn, &QPushButton::clicked, this, &BookTicketDialog::onBookTicket);
}

void BookTicketDialog::loadFilms()
{
    char message[2048];
    sprintf(message, "SHOW_FILMS\r\n");
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (showQtResponseCodeMessage(this, result)) return;
    filmListWidget->clear();
    
    if (result != FIND_FILM_SUCCESS && result != NO_FILMS) {
        QMessageBox::warning(this, "Error", "Failed to load films!");
        return;
    }
    if (result == NO_FILMS) {
        QMessageBox::information(this, "Info", "No films available!");
        return;
    }
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        filmListWidget->addItem(QString::fromUtf8(row_text));
    }
}

void BookTicketDialog::loadCinemas(const QString &filmId)
{
    char message[2048];
    sprintf(message, "SHOW_CINEMA_BY_FILM\r\n%s\r\n", filmId.toUtf8().constData());
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (showQtResponseCodeMessage(this, result)) return;
    cinemaListWidget->clear();
    
    if (result != BROWSE_THEATER_SUCCESS && result != NO_CINEMAS) {
        QMessageBox::warning(this, "Error", "Failed to load cinemas!");
        return;
    }
    if (result == NO_CINEMAS) {
        QMessageBox::information(this, "Info", "No cinemas available for this film!");
        return;
    }
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        cinemaListWidget->addItem(QString::fromUtf8(row_text));
    }
}

void BookTicketDialog::loadShowtimes(const QString &filmId, const QString &cinemaId)
{
    char message[2048];
    sprintf(message, "SHOW_TIME_BY_FILM_CINEMA\r\n%s\r\n%s\r\n", 
            filmId.toUtf8().constData(), 
            cinemaId.toUtf8().constData());
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (showQtResponseCodeMessage(this, result)) return;
    showtimeListWidget->clear();
    
    if (result != BROWSE_TIME_SUCCESS && result != NO_SHOWTIMES) {
        QMessageBox::warning(this, "Error", "Failed to load showtimes!");
        return;
    }
    if (result == NO_SHOWTIMES) {
        QMessageBox::information(this, "Info", "No showtimes available!");
        return;
    }
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        showtimeListWidget->addItem(QString::fromUtf8(row_text));
    }
}

void BookTicketDialog::request(const QString &payload,
                               std::function<void(int, const QStringList &)> complete)
{
    if (requestInProgress) return;
    requestInProgress = true;
    stackedWidget->setEnabled(false);

    auto *watcher = new QFutureWatcher<Response>(this);
    connect(watcher, &QFutureWatcher<Response>::finished, this, [this, watcher, complete] {
        const Response response = watcher->result();
        watcher->deleteLater();
        requestInProgress = false;
        stackedWidget->setEnabled(true);
        complete(response.first, response.second);
    });

    const int fd = sockfd;
    const QByteArray bytes = payload.toUtf8();
    watcher->setFuture(QtConcurrent::run([fd, bytes]() -> Response {
        MovieResponse reply;
        const int code = sendMessage(fd, bytes.constData()) < 0 ? -1 : receive_response(fd, &reply);
        QStringList lines;
        if (code >= 0) {
            while (const char *line = next_response_line(&reply)) {
                lines.append(QString::fromUtf8(line));
            }
        }
        return {code, lines};
    }));
}

void BookTicketDialog::loadSeats(const QString &showtimeId)
{
    resetSeatGrid();
    request("SHOW_SEATS\r\n" + showtimeId, [this](int result, const QStringList &lines) {
        if (result == NO_SEATS || result == NO_SEATS_AVAILABLE) {
            QMessageBox::information(this, "Seats", "No seats available.");
            return;
        }
        if (result != VIEW_CHAIR_SUCCESS) {
            showBookingError(result, "Failed to load seats.");
            return;
        }

        QString rowName;
        int row = -1;
        int column = 1;
        for (const QString &line : lines) {
            const QStringList fields = line.split('|');
            bool validId = false;
            const int id = fields.size() == 4 ? fields[1].toInt(&validId) : 0;
            if (!validId || id <= 0 || fields[0] != "SEAT" || seatButtons.contains(fields[1]) ||
                (fields[3] != "AVAILABLE" && fields[3] != "HELD" && fields[3] != "BOOKED")) {
                resetSeatGrid();
                showBookingError(result, "The server returned invalid seat data.");
                return;
            }

            const int separator = fields[2].indexOf('-');
            if (separator < 1 || separator == fields[2].size() - 1) {
                resetSeatGrid();
                showBookingError(result, "The server returned an invalid seat label.");
                return;
            }
            const QString currentRow = fields[2].left(separator);
            if (currentRow != rowName) {
                rowName = currentRow;
                seatGridLayout->addWidget(new QLabel(rowName), ++row, 0);
                column = 1;
            }
            const QString number = fields[2].mid(separator + 1);
            const QString label = number.startsWith(rowName) ? number : fields[2];
            const QString seatId = fields[1];
            auto *button = new QPushButton(label);
            button->setMinimumSize(44, 36);
            button->setProperty("seatLabel", label);
            setSeatState(button, fields[3]);
            seatButtons.insert(seatId, button);
            seatGridLayout->addWidget(button, row, column++);
            connect(button, &QPushButton::clicked, this, [this, seatId] { toggleSeatSelection(seatId); });
        }
    });
}

void BookTicketDialog::resetSeatGrid()
{
    selectedSeatIds.clear();
    selectedSeatLabels.clear();
    seatButtons.clear();
    while (auto *item = seatGridLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    updateSelectedSeatsLabel();
}

void BookTicketDialog::updateSelectedSeatsLabel()
{
    selectedSeatsLabel->setText(selectedSeatLabels.isEmpty()
        ? "Selected seats: none"
        : QString("Selected seats (%1/%2): %3")
            .arg(selectedSeatLabels.size()).arg(MaxSeats).arg(selectedSeatLabels.join(", ")));
    selectSeatBtn->setEnabled(!selectedSeatIds.isEmpty());
}

void BookTicketDialog::toggleSeatSelection(const QString &seatId)
{
    auto *button = seatButtons.value(seatId, nullptr);
    if (!button || requestInProgress) return;

    const QString state = button->property("seatState").toString();
    if (state == "AVAILABLE") {
        if (selectedSeatIds.size() >= MaxSeats) {
            QMessageBox::warning(this, "Seat Limit", "You can select up to 10 seats.");
            return;
        }
        selectedSeatIds.append(seatId);
        selectedSeatLabels.append(button->text());
        setSeatState(button, "SELECTED");
    } else if (state == "SELECTED") {
        const int index = selectedSeatIds.indexOf(seatId);
        selectedSeatLabels.removeAt(index);
        selectedSeatIds.removeAt(index);
        setSeatState(button, "AVAILABLE");
    }
    updateSelectedSeatsLabel();
}

void BookTicketDialog::onSelectFilm()
{
    QListWidgetItem *item = filmListWidget->currentItem();
    if (!item) {
        QMessageBox::warning(this, "Warning", "Please select a film!");
        return;
    }
    
    QString selectedText = item->text();
    QStringList parts = selectedText.split(".");
    if (parts.isEmpty()) return;
    
    selectedFilmId = parts[0].trimmed();
    
    loadCinemas(selectedFilmId);
    stackedWidget->setCurrentWidget(cinemaPage);
}

void BookTicketDialog::onSelectCinema()
{
    QListWidgetItem *item = cinemaListWidget->currentItem();
    if (!item) {
        QMessageBox::warning(this, "Warning", "Please select a cinema!");
        return;
    }
    
    QString selectedText = item->text();
    QStringList parts = selectedText.split(".");
    if (parts.isEmpty()) return;
    
    selectedCinemaId = parts[0].trimmed();
    
    loadShowtimes(selectedFilmId, selectedCinemaId);
    stackedWidget->setCurrentWidget(showtimePage);
}

void BookTicketDialog::onSelectShowtime()
{
    QListWidgetItem *item = showtimeListWidget->currentItem();
    if (!item) {
        QMessageBox::warning(this, "Warning", "Please select a showtime!");
        return;
    }
    
    QString selectedText = item->text();
    QStringList parts = selectedText.split(".");
    if (parts.isEmpty()) return;
    
    selectedShowtimeId = parts[0].trimmed();
    
    seatStatusLabel->clear();
    stackedWidget->setCurrentWidget(seatPage);
    loadSeats(selectedShowtimeId);
}

void BookTicketDialog::onBookTicket()
{
    if (requestInProgress || selectedSeatIds.isEmpty() || !booking.id.isEmpty()) return;

    const QString seatIds = selectedSeatIds.join(',');
    seatStatusLabel->clear();
    bookingClock.start();
    request("BOOK_TICKETS\r\n" + selectedShowtimeId + "\r\n" + seatIds,
            [this, seatIds](int result, const QStringList &lines) {
        if (result != BOOK_TICKETS_SUCCESS) {
            showBookingError(result, "Failed to hold seats.");
            if (result == SEAT_TAKEN || result == INVALID_SEAT_LIST) loadSeats(selectedShowtimeId);
            return;
        }

        const QStringList fields = bookingFields(lines, 6, "PENDING");
        if (fields.isEmpty() || fields[5] != seatIds) {
            showBookingError(result, "The server confirmed the hold but returned invalid booking details.");
            loadSeats(selectedShowtimeId);
            return;
        }
        booking = {fields[1], fields[3], fields[4], fields[5].split(',')};
        bookingLabel->setText(QString("Booking %1 · PENDING\nSeats held (%2): %3\nTotal: %4\n"
                                      "Expires at (server time): %5")
                              .arg(booking.id).arg(booking.seatIds.size())
                              .arg(selectedSeatLabels.join(", "), booking.total, booking.expiresAt));
        stackedWidget->setCurrentWidget(bookingPage);
        walletBalanceLabel->setText("Loading wallet balance…");
        updateCountdown();
        countdownTimer->start();
        request("WALLET_BALANCE", [this](int code, const QStringList &lines) {
            const QString prefix = "BALANCE|";
            if (code == WALLET_BALANCE_SUCCESS && lines.size() == 1 && lines.first().startsWith(prefix)) {
                walletBalanceLabel->setText("Wallet balance: " + lines.first().mid(prefix.size()));
            } else {
                walletBalanceLabel->setText("Wallet balance unavailable.");
            }
            updateCountdown();
        });
    });
}

void BookTicketDialog::resolveBooking(bool pay)
{
    if (requestInProgress || booking.id.isEmpty()) return;
    const QString command = pay ? "PAY_BOOKING" : "CANCEL_BOOKING";
    request(command + "\r\n" + booking.id, [this, pay](int result, const QStringList &lines) {
        if (pay && result == PAY_BOOKING_SUCCESS) {
            const QStringList fields = bookingFields(lines, 5, "PAID");
            if (fields.isEmpty() || fields[1] != booking.id) {
                finishBooking(QString("Booking %1 · PAID. Payment details could not be read.").arg(booking.id));
            } else {
                finishBooking(QString("Booking %1 · PAID\nTotal: %2\nWallet balance: %3")
                              .arg(fields[1], fields[3], fields[4]));
            }
            return;
        }
        if (!pay && result == CANCEL_BOOKING_SUCCESS) {
            finishBooking(QString("Booking %1 cancelled. Seats released.").arg(booking.id));
            return;
        }

        {
            // The message box runs a nested event loop. Defer expiry handling until it closes.
            const QScopedValueRollback<bool> guard(requestInProgress, true);
            showBookingError(result, pay ? "Payment failed." : "Cancellation failed.");
        }
        if (result == PAY_ALREADY_DONE || result == BOOKING_EXPIRED ||
            result == BOOKING_NOT_FOUND || result == BOOKING_NOT_PENDING) {
            finishBooking(QString("Booking %1 is no longer pending.").arg(booking.id));
        } else {
            updateCountdown();
        }
    });
}

void BookTicketDialog::updateCountdown()
{
    if (booking.id.isEmpty()) return;

    // expires_at is a database-local timestamp. The response supplies no time zone
    // or server clock, so estimate the hold with a monotonic clock on this client.
    const qint64 seconds = qMax<qint64>(0, (HoldDurationMs - bookingClock.elapsed() + 999) / 1000);
    countdownLabel->setText(QString("%1:%2").arg(seconds / 60, 2, 10, QChar('0'))
                            .arg(seconds % 60, 2, 10, QChar('0')));
    if (seconds == 0) {
        countdownTimer->stop();
        if (!requestInProgress) {
            finishBooking(QString("The estimated hold time for booking %1 has expired.").arg(booking.id));
        }
    }
}

void BookTicketDialog::finishBooking(const QString &message)
{
    countdownTimer->stop();
    booking = {};
    seatStatusLabel->setText(message);
    stackedWidget->setCurrentWidget(seatPage);
    loadSeats(selectedShowtimeId);
}

void BookTicketDialog::showBookingError(int code, const QString &fallback)
{
    if (!showQtResponseCodeMessage(this, code)) {
        const QString message = code < 0 ? "Connection or response error." : fallback;
        QMessageBox::warning(this, "Booking", message + QString(" (%1)").arg(code));
    }
}

void BookTicketDialog::onBackToStart()
{
    stackedWidget->setCurrentWidget(filmPage);
}
