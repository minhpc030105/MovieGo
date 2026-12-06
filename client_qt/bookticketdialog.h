#ifndef BOOKTICKETDIALOG_H
#define BOOKTICKETDIALOG_H

#include <QDialog>
#include <QElapsedTimer>
#include <functional>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QStackedWidget>
#include <QMap>
#include <QStringList>

class QGridLayout;
class QTimer;

class BookTicketDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BookTicketDialog(int sockfd, QWidget *parent = nullptr);
    void reject() override;

private slots:
    void onSelectFilm();
    void onSelectCinema();
    void onSelectShowtime();
    void onBookTicket();
    void onBackToStart();

private:
    void setupUI();
    void loadFilms();
    void loadCinemas(const QString &filmId);
    void loadShowtimes(const QString &filmId, const QString &cinemaId);
    void loadSeats(const QString &showtimeId);
    void resetSeatGrid();
    void request(const QString &payload, std::function<void(int, const QStringList &)> complete);
    void resolveBooking(bool pay);
    void updateCountdown();
    void finishBooking(const QString &message);
    void showBookingError(int code, const QString &fallback);
    void updateSelectedSeatsLabel();
    void toggleSeatSelection(const QString &seatId);
    
    int sockfd;
    bool requestInProgress = false;
    
    QStackedWidget *stackedWidget;
    
    // Step 1: Select Film
    QWidget *filmPage;
    QListWidget *filmListWidget;
    QPushButton *selectFilmBtn;
    
    // Step 2: Select Cinema
    QWidget *cinemaPage;
    QListWidget *cinemaListWidget;
    QPushButton *selectCinemaBtn;
    QPushButton *backFromCinemaBtn;
    
    // Step 3: Select Showtime
    QWidget *showtimePage;
    QListWidget *showtimeListWidget;
    QPushButton *selectShowtimeBtn;
    QPushButton *backFromShowtimeBtn;
    
    // Step 4: Select Seat
    QWidget *seatPage;
    QGridLayout *seatGridLayout;
    QLabel *selectedSeatsLabel;
    QPushButton *selectSeatBtn;
    QPushButton *backFromSeatBtn;
    QMap<QString, QPushButton *> seatButtons;
    QStringList selectedSeatIds;
    QStringList selectedSeatLabels;
    
    QLabel *seatStatusLabel;

    QWidget *bookingPage;
    QLabel *bookingLabel;
    QLabel *walletBalanceLabel;
    QLabel *countdownLabel;
    QTimer *countdownTimer;
    QElapsedTimer bookingClock;

    struct Booking {
        QString id;
        QString total;
        QString expiresAt;
        QStringList seatIds;
    } booking;

    QString selectedFilmId;
    QString selectedCinemaId;
    QString selectedShowtimeId;
};

#endif
