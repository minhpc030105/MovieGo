#include "bookticketdialog.h"
#include "responsecodes.h"
#include <QByteArray>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QMessageBox>

extern "C" {
    #include "../lib/socket/socket.h"
    #include "../lib/messages/message.h"
    #include "../client/headers/menu.h"
}

BookTicketDialog::BookTicketDialog(int sockfd, QWidget *parent)
    : QDialog(parent), sockfd(sockfd)
{
    setWindowTitle("Book Ticket");
    setMinimumSize(600, 500);
    setupUI();
    loadFilms();
}

BookTicketDialog::~BookTicketDialog()
{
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
    
    QLabel *seatLabel = new QLabel("Step 4: Select a Seat", seatPage);
    seatLabel->setStyleSheet("font-size: 16px; font-weight: bold; margin-bottom: 10px;");
    seatLabel->setAlignment(Qt::AlignCenter);
    
    QScrollArea *seatScroll = new QScrollArea(seatPage);
    seatScroll->setWidgetResizable(true);
    QWidget *seatGrid = new QWidget(seatScroll);
    seatGridLayout = new QGridLayout(seatGrid);
    seatGridLayout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    seatScroll->setWidget(seatGrid);

    selectedSeatsLabel = new QLabel("Selected seats: none", seatPage);
    selectedSeatsLabel->setAlignment(Qt::AlignCenter);
    
    QHBoxLayout *seatBtnLayout = new QHBoxLayout();
    backFromSeatBtn = new QPushButton("← Back", seatPage);
    selectSeatBtn = new QPushButton("Confirm Booking", seatPage);
    backFromSeatBtn->setMinimumHeight(40);
    selectSeatBtn->setMinimumHeight(40);
    selectSeatBtn->setStyleSheet("background-color: #4CAF50; color: white; font-weight: bold;");
    seatBtnLayout->addWidget(backFromSeatBtn);
    seatBtnLayout->addWidget(selectSeatBtn);
    
    seatLayout->addWidget(seatLabel);
    seatLayout->addWidget(seatScroll, 1);
    seatLayout->addWidget(selectedSeatsLabel);
    seatLayout->addLayout(seatBtnLayout);
    
    // Add pages to stacked widget
    stackedWidget->addWidget(filmPage);
    stackedWidget->addWidget(cinemaPage);
    stackedWidget->addWidget(showtimePage);
    stackedWidget->addWidget(seatPage);
    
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

void BookTicketDialog::loadSeats(const QString &showtimeId)
{
    resetSeatGrid();
    char message[2048];
    sprintf(message, "SHOW_SEATS\r\n%s\r\n", showtimeId.toUtf8().constData());
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (showQtResponseCodeMessage(this, result)) return;
    
    if (result == INVALID_REQUEST || result == INVALID_SHOWTIME) {
        QMessageBox::warning(this, "Error", "Invalid showtime!");
        return;
    }
    if (result == NO_SEATS_AVAILABLE || result == NO_SEATS) {
        QMessageBox::information(this, "Info", "No seats available!");
        return;
    }
    if (result != VIEW_CHAIR_SUCCESS) {
        QMessageBox::warning(this, "Error", "Failed to load seats!");
        return;
    }
    
    bool hasSeats = false;
    bool malformedSeat = false;
    QString currentRow;
    int row = -1;
    int column = 1;
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        QString msg = QString::fromUtf8(row_text);
        QStringList parts = msg.split("|");
        bool validId = false;
        if ((parts.size() != 3 && parts.size() != 4) || parts[0] != "SEAT") {
            malformedSeat = true;
            continue;
        }
        parts[1].trimmed().toULongLong(&validId);
        const QString seatId = parts[1].trimmed();
        const QString label = parts[2].trimmed();
        const int separator = label.indexOf('-');
        if (!validId || seatButtons.contains(seatId) ||
            separator <= 0 || separator == label.size() - 1) {
            malformedSeat = true;
            continue;
        }

        const QString state = parts.size() == 4 ? parts[3] : "AVAILABLE";
        if (state != "AVAILABLE" && state != "HELD" && state != "BOOKED") {
            malformedSeat = true;
            continue;
        }
        const QString rowName = label.left(separator);
        if (rowName != currentRow) {
            currentRow = rowName;
            seatGridLayout->addWidget(new QLabel(rowName), ++row, 0);
            column = 1;
        }
        const QString number = label.mid(separator + 1);
        const QString seatLabel = number.startsWith(rowName) ? number : label;
        QPushButton *button = new QPushButton(seatLabel);
        button->setMinimumSize(40, 36);
        button->setProperty("seatState", state);
        button->setEnabled(state == "AVAILABLE");
        if (state == "AVAILABLE") {
            button->setStyleSheet("background-color: #eeeeee; color: black;");
            hasSeats = true;
        } else if (state == "HELD") {
            button->setStyleSheet("background-color: #ffcc57; color: black;");
        } else {
            button->setStyleSheet("background-color: #f44336; color: white;");
        }
        seatGridLayout->addWidget(button, row, column++);
        seatButtons.insert(seatId, button);
        connect(button, &QPushButton::clicked, this, [this, seatId]() { toggleSeatSelection(seatId); });
    }

    if (malformedSeat) {
        resetSeatGrid();
        QMessageBox::warning(this, "Error", "The server returned invalid seat data.");
        return;
    }
    
    if (!hasSeats) {
        selectSeatBtn->setEnabled(false);
    } else {
        selectSeatBtn->setEnabled(true);
    }
}

void BookTicketDialog::resetSeatGrid()
{
    selectedSeatIds.clear();
    selectedSeatLabels.clear();
    seatButtons.clear();
    while (QLayoutItem *item = seatGridLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    updateSelectedSeatsLabel();
    selectSeatBtn->setEnabled(false);
}

void BookTicketDialog::updateSelectedSeatsLabel()
{
    selectedSeatsLabel->setText(selectedSeatLabels.isEmpty()
        ? "Selected seats: none"
        : "Selected seats: " + selectedSeatLabels.join(", "));
}

void BookTicketDialog::toggleSeatSelection(const QString &seatId)
{
    QPushButton *button = seatButtons.value(seatId, nullptr);
    if (!button) return;

    QString state = button->property("seatState").toString();
    if (state == "AVAILABLE") {
        if (selectedSeatIds.size() >= 10) {
            QMessageBox::warning(this, "Seat Limit",
                                 "You can select up to 10 seats.");
            return;
        }
        selectedSeatIds.append(seatId);
        selectedSeatLabels.append(button->text());
        button->setProperty("seatState", "SELECTED");
        button->setStyleSheet("background-color: #4caf50; color: white;");
    } else if (state == "SELECTED") {
        int selectedIndex = selectedSeatIds.indexOf(seatId);
        if (selectedIndex >= 0) {
            selectedSeatLabels.removeAt(selectedIndex);
            selectedSeatIds.removeAt(selectedIndex);
        }
        button->setProperty("seatState", "AVAILABLE");
        button->setStyleSheet("background-color: #eeeeee; color: black;");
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
    
    loadSeats(selectedShowtimeId);
    stackedWidget->setCurrentWidget(seatPage);
}

void BookTicketDialog::onBookTicket()
{
    if (selectedSeatIds.isEmpty()) {
        QMessageBox::warning(this, "Warning", "Please select a seat!");
        return;
    }

    if (selectedSeatIds.size() > 1) {
        QMessageBox::information(this, "Booking Not Available",
                                 "The server does not support booking multiple seats yet. "
                                 "Your selected seats are kept for the future booking flow.");
        return;
    }
    
    // Send booking request
    char message[2048];
    QByteArray showtimeId = selectedShowtimeId.toUtf8();
    QByteArray seatId = selectedSeatIds.first().toUtf8();
    makeBookTicketMessage(showtimeId.data(), seatId.data(), message);
    sendMessage(sockfd, message);
    
    int result = recvResult(sockfd);
    
    if (result == BOOK_TICKET_SUCCESS) {
        QMessageBox::information(this, "Success", "Ticket booked successfully!");
        accept();
    } else if (showQtResponseCodeMessage(this, result)) {
        return;
    } else {
        QMessageBox::critical(this, "Failed", "Booking failed! Seat may already be booked.");
    }
}

void BookTicketDialog::onBackToStart()
{
    stackedWidget->setCurrentWidget(filmPage);
}
