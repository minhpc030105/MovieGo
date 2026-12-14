#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "../../lib/socket/socket.h"
#include "../../lib/messages/message.h"
#include "menu.h"
#include "function.h"
#include "../../lib/resultCodes.h"


#define MAX_BUFFER 1024

void clearKeyboardBuffer() {
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {

    }
}

void handleLogin(int sockfd, char *username, char *password, char *message, int *login_status){
    viewLogin(username, password);
    makeLoginMessage(username, password, message);
    sendMessage(sockfd, message);
    *login_status = recvResult(sockfd);
    if(*login_status == LOGIN_FAIL){
        printf("Your username or password is incorrect!!\n");
    }else if(*login_status == LOGIN_ALREADY){
        printf("Your account is being used in another address!!\n");
    }else if (*login_status == LOGIN_SUCCESS_USER || *login_status == LOGIN_SUCCESS_ADMIN ||
              *login_status == LOGIN_SUCCESS_MANAGER) {
        printf("You have logged in successfully!!\n");
    }else{
        printf("Login failed (result %d).\n", *login_status);
    }
}

void handleRegister(int sockfd, char *message){
    char newName[255], newUsername[255], newPassword[255];

    viewRegister(newName, newUsername, newPassword);
    makeRegisterMessage(newName, newUsername, newPassword, message);
    sendMessage(sockfd, message);

    int result = recvResult(sockfd);
    if (result == REGISTER_SUCCESS) {
        printf("You have registered successfully!!\n");
    } else {
        printf("Username has been existed!!\n");
    }
}

static void show_wallet_response(int sockfd, const char *request, int success) {
    MovieResponse reply;
    int result = sendMessage(sockfd, request) < 0 ? -1 : receive_response(sockfd, &reply);
    if (result != success) {
        if (result == NOT_ENOUGH_BALANCE) puts("Insufficient wallet balance.");
        else if (result == INVALID_WALLET_AMOUNT) puts("Invalid amount. Enter a positive number with at most 2 decimal places.");
        else if (result == REFUND_NOT_ALLOWED) puts("Refund unavailable (must be a paid wallet booking at least 2 hours before showtime).");
        else if (result == WALLET_TOPUP_REJECTED) puts("Top-up rejected (check customer account and wallet limit).");
        else if (result == SERVER_BUSY) puts("Server is busy. Please try again shortly.");
        else printf("Wallet operation could not be confirmed (%d). Check your balance and history.\n", result);
        return;
    }
    const char *line;
    while ((line = next_response_line(&reply)) != NULL) puts(line);
}

static void handle_wallet_menu(int sockfd) {
    show_wallet_response(sockfd, "WALLET_BALANCE", WALLET_BALANCE_SUCCESS);
    puts("1. Recent transactions\n2. Withdraw simulated funds\n3. Back");
    char choice[16];
    if (!fgets(choice, sizeof(choice), stdin)) return;
    if (strcmp(choice, "1\n") == 0) {
        show_wallet_response(sockfd, "VIEW_PAYMENTS", VIEW_PAYMENTS_SUCCESS);
    } else if (strcmp(choice, "2\n") == 0) {
        char amount[32], request[64];
        printf("Amount to withdraw (VND): ");
        if (!fgets(amount, sizeof(amount), stdin)) return;
        if (!strchr(amount, '\n')) {
            clearKeyboardBuffer();
            return;
        }
        amount[strcspn(amount, "\r\n")] = 0;
        snprintf(request, sizeof(request), "WALLET_WITHDRAW\r\n%s", amount);
        show_wallet_response(sockfd, request, WALLET_WITHDRAW_SUCCESS);
    }
}

void handleRequestUser(int sockfd, char *username, char *message) {
    int user_choice;
    do {
        viewUser();
        printf("Choice: ");
        scanf("%d", &user_choice);
        clearKeyboardBuffer();
        switch(user_choice) {
            case 1:{
                handleBrowseFilm(sockfd);
                break;
            }
            case 2:{
                // char *title;
                handleSearchByTitle(sockfd);
                break;
            }
            case 3:{
                handleBookTicket(sockfd);
                break;
            }
            case 4:{
                handleViewTickets(sockfd, username);
                break;
            }
            case 5:{
                handleLogout(sockfd, message);
                user_choice = 0;
                break;
            }
            case 6:{
                printf("%s\n", username);
                handleChangePassword(sockfd, username, message);
                break;
            }
            case 7:
                handle_wallet_menu(sockfd);
                break;
        }
    } while (user_choice != 0);
}

void handleLogout(int sockfd, char *message){
    makeLogoutMessage(message);
    if (sendMessage(sockfd, message) < 0) {
        printf("Failed to send logout request!\n");
        return;
    }
    int result = recvResult(sockfd);
    if (result == LOGOUT_SUCCESS) {
        printf("You have been successfully logged out!!\n");
    } else {
        printf("Logout failed (result %d).\n", result);
    }
}

void handleChangePassword(int sockfd, char *username, char *message){
    (void)username;
    char oldPassword[255], newPassword[255];
    viewChangePassword(oldPassword, newPassword);
    makeChangePasswordMessage(oldPassword, newPassword, message);
    sendMessage(sockfd, message);

    int result = recvResult(sockfd);
    // printf("%d\n", result);
    if (result == CHANGE_PASSWORD_SUCCESS) {
        printf("Changed password successfully\n");
    } else {
        printf("Changed password fail!!\n");
    }
}

/*----------BOOK TICKET--------*/
void handleBookTicket(int sockfd) {
    int choose;
    do{
        bookTicket();
        printf("Choice: ");
        int read_choice = scanf("%d", &choose);
        if (read_choice == EOF) return;
        clearKeyboardBuffer();
        if (read_choice != 1) choose = -1;

        switch(choose){
            case 1:{
                char film_id[255];
                char cinema_id[255];
                char showtime_id[255];
                char seat_id[255];
                char message[2048];

                // Bước 1: Hiển thị danh sách phim
                printf("\n=== SELECT FILM ===\n");
                memset(message, 0, sizeof(message));
                makeShowFilmMessage(message);
                sendMessage(sockfd, message);

                MovieResponse reply;
                int result = receive_response(sockfd, &reply);
                if (result != FIND_FILM_SUCCESS && result != NO_FILMS) {
                    printf("Error loading films!\n");
                    break;
                }
                if (result == NO_FILMS) {
                    printf("No films available!\n");
                    break;
                }

                for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
                    printf("%s\n", row_text);
                }

                printf("Enter film ID: ");
                if (!fgets(film_id, sizeof(film_id), stdin)) return;
                film_id[strcspn(film_id, "\n")] = 0;

                // Bước 2: Hiển thị rạp chiếu phim đó
                printf("\n=== SELECT CINEMA ===\n");
                memset(message, 0, sizeof(message));
                makeShowCinemaByFilmMessage(film_id, message);
                sendMessage(sockfd, message);

                result = receive_response(sockfd, &reply);
                if (result != BROWSE_THEATER_SUCCESS && result != NO_CINEMAS) {
                    printf("Error loading cinemas!\n");
                    break;
                }
                if (result == NO_CINEMAS) {
                    printf("No cinemas available for this film!\n");
                    break;
                }

                for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
                    printf("%s\n", row_text);
                }

                printf("Enter cinema ID: ");
                if (!fgets(cinema_id, sizeof(cinema_id), stdin)) return;
                cinema_id[strcspn(cinema_id, "\n")] = 0;

                // Bước 3: Hiển thị suất chiếu
                printf("\n=== SELECT SHOWTIME ===\n");
                memset(message, 0, sizeof(message));
                makeShowTimeByFilmCinemaMessage(film_id, cinema_id, message);
                sendMessage(sockfd, message);

                result = receive_response(sockfd, &reply);
                if (result != BROWSE_TIME_SUCCESS && result != NO_SHOWTIMES) {
                    printf("Error loading showtimes!\n");
                    break;
                }
                if (result == NO_SHOWTIMES) {
                    printf("No showtimes available!\n");
                    break;
                }

                for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
                    printf("%s\n", row_text);
                }

                printf("Enter showtime ID: ");
                if (!fgets(showtime_id, sizeof(showtime_id), stdin)) return;
                showtime_id[strcspn(showtime_id, "\n")] = 0;

                // Bước 4: Hiển thị ghế trống
                printf("\n=== SELECT SEAT ===\n");
                memset(message, 0, sizeof(message));
                makeShowSeatMessage(showtime_id, message);
                sendMessage(sockfd, message);

                result = receive_response(sockfd, &reply);
                if (result == INVALID_REQUEST || result == INVALID_SHOWTIME) {
                    printf("Invalid showtime!\n");
                    break;
                }
                if (result == NO_SEATS_AVAILABLE || result == NO_SEATS) {
                    printf("No seats available!\n");
                    break;
                }
                if (result != VIEW_CHAIR_SUCCESS) {
                    printf("Error loading seats!\n");
                    break;
                }

                const char *available_ids[MAX_RESP_BUF_SIZE / 16];
                size_t available_count = 0;

                for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
                    if (strncmp(row_text, "SEAT|", 5) == 0) {
                        char *context = NULL;
                        char *id = strtok_r(row_text + 5, "|", &context);
                        char *seat_name = strtok_r(NULL, "|", &context);
                        char *state = strtok_r(NULL, "|", &context);
                        if (id && seat_name && state && strcmp(state, "AVAILABLE") == 0) {
                            printf("ID: %-4s  Seat: %s\n", id, seat_name);
                            available_ids[available_count++] = id;
                        }
                    }
                }
                if (!available_count) {
                    printf("No seats available!\n");
                    break;
                }
                printf("Enter 1 to 10 available seat IDs, separated by commas: ");
                if (!fgets(seat_id, sizeof(seat_id), stdin)) return;
                if (!strchr(seat_id, '\n') && !feof(stdin)) {
                    clearKeyboardBuffer();
                    puts("Seat list is too long.");
                    break;
                }
                seat_id[strcspn(seat_id, "\r\n")] = 0;
                const char *selected[10];
                size_t count = 0;
                char seat_list[sizeof(seat_id)];
                strcpy(seat_list, seat_id);
                char *remaining = seat_list;
                bool valid = true;
                while (remaining && count < sizeof(selected) / sizeof(selected[0])) {
                    char *id = strsep(&remaining, ",");
                    size_t i = 0;
                    while (i < available_count && strcmp(id, available_ids[i]) != 0) i++;
                    if (i == available_count) {
                        valid = false;
                        break;
                    }
                    size_t duplicate = 0;
                    while (duplicate < count && strcmp(id, selected[duplicate]) != 0) duplicate++;
                    if (duplicate < count) {
                        valid = false;
                        break;
                    }
                    selected[count++] = id;
                }
                if (!valid || remaining || !count) {
                    puts("Choose 1 to 10 distinct available seats.");
                    break;
                }
                snprintf(message, sizeof(message), "BOOK_TICKETS\r\n%s\r\n%s", showtime_id, seat_id);
                if (sendMessage(sockfd, message) < 0) return;
                result = receive_response(sockfd, &reply);
                if (result != BOOK_TICKETS_SUCCESS) {
                    if (result == SEAT_TAKEN) puts("One or more seats were just taken. Choose again.");
                    else if (result == TOO_MANY_PENDING_BOOKINGS) puts("You have too many pending bookings. Pay or cancel one first.");
                    else if (result == INVALID_SHOWTIME) puts("Showtime is invalid or has already started.");
                    else if (result == INVALID_SEAT_LIST) puts("Invalid seat list. Refresh seats and try again.");
                    else if (result == SERVER_BUSY) puts("Server is busy. Please try again shortly.");
                    else printf("Could not hold seats (%d).\n", result);
                    break;
                }

                unsigned long long booking_id;
                char total[32], expires_at[32];
                const char *booking = next_response_line(&reply);
                if (!booking || sscanf(booking, "BOOKING|%llu|PENDING|%31[^|]|%31[^|]",
                                       &booking_id, total, expires_at) != 3) {
                    puts("Invalid booking confirmation from server.");
                    break;
                }
                printf("Booking %llu total: %s. Hold expires at %s (server time).\n",
                       booking_id, total, expires_at);
                char confirm[16];
                for (;;) {
                    printf("Pay with wallet [y] or cancel booking [n]: ");
                    if (!fgets(confirm, sizeof(confirm), stdin)) {
                        strcpy(confirm, "n");
                        break;
                    }
                    if (!strchr(confirm, '\n') && !feof(stdin)) {
                        clearKeyboardBuffer();
                        continue;
                    }
                    confirm[strcspn(confirm, "\r\n")] = 0;
                    if (strcmp(confirm, "y") == 0 || strcmp(confirm, "n") == 0) break;
                }
                bool pay = confirm[0] == 'y';
                snprintf(message, sizeof(message), "%s\r\n%llu",
                         pay ? "PAY_BOOKING" : "CANCEL_BOOKING", booking_id);
                if (sendMessage(sockfd, message) < 0) return;
                result = receive_response(sockfd, &reply);
                if (result == PAY_BOOKING_SUCCESS) {
                    puts("Payment successful. Your tickets are ready.");
                } else if (result == CANCEL_BOOKING_SUCCESS) {
                    puts("Booking cancelled. Seats released.");
                } else if (result == NOT_ENOUGH_BALANCE) {
                    puts("Insufficient wallet balance.");
                    snprintf(message, sizeof(message), "CANCEL_BOOKING\r\n%llu", booking_id);
                    if (sendMessage(sockfd, message) < 0) return;
                    result = receive_response(sockfd, &reply);
                    if (result == CANCEL_BOOKING_SUCCESS) puts("Booking cancelled. Seats released.");
                    else printf("Could not cancel booking (%d).\n", result);
                } else if (result == BOOKING_EXPIRED) {
                    puts("The seat hold has expired or was cancelled.");
                } else if (result == PAY_ALREADY_DONE) {
                    puts("This booking was already paid.");
                } else {
                    printf("Could not complete booking %llu (%d).\n", booking_id, result);
                }
                break;
            }
            case 2:{
                choose = 0;
                break;
            }
            default:
                printf("Invalid choice!\n");
        }
    } while(choose != 0);
}

/*----------END BOOK TICKET--------*/


/*----------FIND FILM--------*/
void handleSearchByTitle(int sockfd){
    char title[255] = {0};
    char message[1024] = {0};
    
    printf("\nEnter film title to search: ");
    fgets(title, sizeof(title), stdin);
    title[strcspn(title, "\n")] = 0;
    
    makeSearchFilmByTitleMessage(title, message);
    sendMessage(sockfd, message);

    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if(result == FIND_FILM_SUCCESS){
        printf("\n=== SEARCH RESULTS ===\n");
        for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
            printf("%s\n", row_text);
        }
    }else if(result == FIND_FILM_FAIL){
        printf("\nNo films found!\n");
    }
}
/*----------END FIND FILM--------*/



/*----------BROWSE FILM--------*/

// Browse theo thể loại
void handleBrowseFollowCategory(int sockfd){
    char category_id[255];
    char message[2048];

    printf("\n=== BROWSE FILM BY CATEGORY ===\n");
    
    // Show category list
    memset(message, 0, sizeof(message));
    makeShowCategoryMessage(message);
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result != SHOW_CATEGORY_SUCCESS && result != NO_CATEGORIES) {
        printf("Error loading categories!\n");
        return;
    }
    if (result == NO_CATEGORIES) {
        printf("No categories available!\n");
        return;
    }
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }

    printf("Enter category ID: ");
    fgets(category_id, sizeof(category_id), stdin);
    category_id[strcspn(category_id, "\n")] = 0;

    memset(message, 0, sizeof(message));
    makeBrowseFollowCategoryMessage(category_id, message);
    sendMessage(sockfd, message);

    result = receive_response(sockfd, &reply);
    if(result == BROWSE_CATEGORY_SUCCESS){
        printf("\n=== FILM LIST ===\n");
        for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
            printf("%s\n", row_text);
        }
    } else {
        printf("\nNo films found in this category!\n");
    }
}

// Browse theo rạp
void handleBrowseFollowCinema(int sockfd){
    char cinema_id[255];
    char message[2048];

    printf("\n=== BROWSE FILM BY CINEMA ===\n");
    
    memset(message, 0, sizeof(message));
    makeShowCinemaMessage(message);
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result != BROWSE_THEATER_SUCCESS && result != NO_CINEMAS) {
        printf("Error loading cinemas!\n");
        return;
    }
    if (result == NO_CINEMAS) {
        printf("No cinemas available!\n");
        return;
    }
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }

    printf("Enter cinema ID: ");
    fgets(cinema_id, sizeof(cinema_id), stdin);
    cinema_id[strcspn(cinema_id, "\n")] = 0;

    memset(message, 0, sizeof(message));
    makeBrowseFollowCinemaMessage(cinema_id, message);
    sendMessage(sockfd, message);

    result = receive_response(sockfd, &reply);
    if(result == BROWSE_THEATER_SUCCESS){
        printf("\n=== FILM LIST ===\n");
        for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
            printf("%s\n", row_text);
        }
    } else {
        printf("\nNo films found in this cinema!\n");
    }
}

// Browse theo giờ chiếu
void handleBrowseFollowShowTime(int sockfd){
    char time_slot[255];
    char message[2048];

    printf("\n=== SELECT FILM BY SHOWTIME ===\n");
    
    // Hiển thị danh sách giờ chiếu
    memset(message, 0, sizeof(message));
    makeShowPremieredTimeMessage(message);
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result != BROWSE_TIME_SUCCESS && result != NO_SHOWTIMES) {
        printf("Error loading showtimes!\n");
        return;
    }
    if (result == NO_SHOWTIMES) {
        printf("No showtimes available!\n");
        return;
    }
    
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }

    printf("Enter showtime ID: ");
    fgets(time_slot, sizeof(time_slot), stdin);
    time_slot[strcspn(time_slot, "\n")] = 0;

    memset(message, 0, sizeof(message));
    makeBrowseFollowPremieredTimeMessage(time_slot, message);
    sendMessage(sockfd, message);

    result = receive_response(sockfd, &reply);
    if(result == BROWSE_TIME_SUCCESS){
        printf("\n=== FILM LIST ===\n");
        for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
            printf("%s\n", row_text);
        }
    } else {
        printf("\nNo films found in this time slot!\n");
    }
}

void handleBrowseFilm(int sockfd){
    int choice;
    do{
        browseFilm();
        printf("Choice: ");
        scanf("%d", &choice);
        clearKeyboardBuffer();
        
        switch(choice){
            case 1: handleBrowseFollowCategory(sockfd); break;
            case 2: handleBrowseFollowCinema(sockfd); break;
            case 3: choice = 0; break;
            default: printf("Invalid choice!\n");
        }
    } while(choice != 0);
}

/*----------END BROWSE FILM--------*/

/*----------TICKET----------*/
void handleViewTickets(int sockfd, char *username) {
    (void)username;
    char message[2048];

    printf("\n=== MY TICKETS ===\n");

    // 1. Get all tickets
    memset(message, 0, sizeof(message));
    makeViewTicketsMessage(message);
    sendMessage(sockfd, message);

    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result == NO_TICKETS) {
        printf("\nNo tickets found.\n");
        return;
    }
    if (result == FAILED_RETRIEVE) {
        printf("\nFailed to retrieve tickets.\n");
        return;
    }
    if (result != VIEW_CHAIR_SUCCESS) {
        printf("\nError loading tickets!\n");
        return;
    }

    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }

    int choice = 0;
    do {
        viewTicket();
        printf("Choice: ");
        scanf("%d", &choice);
        clearKeyboardBuffer();
        
        switch (choice)
        {
        case 1: {
            handleViewTicketDetail(sockfd);
            break;
        }
        case 2: {
            choice = 0;
            break;
        }
        case 3: {
            char ticket_id[32], confirm[16], request[64];
            printf("Ticket ID from the order to cancel: ");
            if (!fgets(ticket_id, sizeof(ticket_id), stdin)) return;
            if (!strchr(ticket_id, '\n')) {
                clearKeyboardBuffer();
                break;
            }
            ticket_id[strcspn(ticket_id, "\r\n")] = 0;
            printf("Cancel all seats in the order and refund the payment? [y/N] ");
            if (!fgets(confirm, sizeof(confirm), stdin) || strcmp(confirm, "y\n") != 0) break;
            snprintf(request, sizeof(request), "REFUND_BOOKING\r\n%s", ticket_id);
            show_wallet_response(sockfd, request, REFUND_BOOKING_SUCCESS);
            return;
        }
        default:
            printf("Invalid choice!\n");
            break;
        }
    } while (choice != 0);
    
}

// View detail information of a ticket
void handleViewTicketDetail(int sockfd){
    char ticket_id[50];
    char message[2048];
    
    printf("Enter ticket ID: ");
    fgets(ticket_id, sizeof(ticket_id), stdin);
    ticket_id[strcspn(ticket_id, "\n")] = 0;
    
    memset(message, 0, sizeof(message));
    makeViewTicketDetailMessage(ticket_id, message);
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result == TICKET_NOT_FOUND) {
        printf("\nTicket not found!\n");
        return;
    }
    if (result != VIEW_CHAIR_SUCCESS) {
        printf("\nError loading ticket detail!\n");
        return;
    }
    
    // printf("\n--- Ticket Detail ---\n");
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }

    printf("\n=== End of Ticket Detail ===\n\n");
}

/*----------END TICKET----------*/

/*----------MANAGER--------*/
void handleRequestManager(int sockfd, char *username, char *message) {
    (void)username;
    int manager_choice = 0;
    do {
        viewManager();
        printf("Choice: ");
        scanf("%d", &manager_choice);
        clearKeyboardBuffer();
        switch (manager_choice) {
            case 1: {
                handleAddFilm(sockfd);
                break;
            }
            case 2: {
                handleAddShowTime(sockfd);
                break;
            }    
            case 3: {
                handleBrowseFilm(sockfd);
                break;
            }
            case 4: {
                handleLogout(sockfd, message);
                manager_choice = 0;
                break;
            }
            default: {
                printf("Invalid choice!\n");
                break;
            }
        }
    } while(manager_choice != 0);
}

/*-----ADD FILM-----*/

void handleAddFilm(int sockfd) {
    char title[255];
    char category_id[20];
    char show_time[20];
    char message[2048];

    printf("\n=== ADD NEW FILM ===\n");
    // 1. Show all categories
    memset(message, 0, sizeof(message));
    makeShowCategoryMessage(message);
    sendMessage(sockfd, message);

    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result != SHOW_CATEGORY_SUCCESS && result != NO_CATEGORIES) {
        printf("Error loading categories!\n");
        return;
    }
    if (result == NO_CATEGORIES) {
        printf("No categories available!\n");
        return;
    }

    printf("\nAvailable Categories: \n");
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }
    // 2. Enter film info
    printf("Enter film title: ");
    fgets(title, sizeof(title), stdin);
    title[strcspn(title, "\n")] = 0;    

    if (strlen(title) == 0) {
        printf("Title cannot be empty!\n");
        return;
    }
    printf("Enter category ID: ");
    fgets(category_id, sizeof(category_id), stdin);
    category_id[strcspn(category_id, "\n")] = 0;    

    printf("Enter show time (in minutes): ");
    fgets(show_time, sizeof(show_time), stdin);
    show_time[strcspn(show_time, "\n")] = 0; 
    
    int duration = atoi(show_time);
    if (duration <= 0) {
        printf("Invalid show time!\n");
        return;
    }

    // 3. Send message to server
    memset(message, 0, sizeof(message));
    makeAddFilmMessage(title, category_id, show_time, message);
    sendMessage(sockfd, message);

    // 4. Receive result from server
    result = receive_response(sockfd, &reply);
    if (result == ADD_FILM_SUCCESS) {
        printf("Add new film successfully!!\n");
    } else if (result == FILM_EXISTS) {
        printf("Film already exists in the system!!\n");
    } else if (result == ADD_FILM_FAIL) {
        printf("Add new film failed!!\n");
    }

}
/*-----END ADD FILM-----*/

/*-----ADD SHOW TIME-----*/
void handleAddShowTime(int sockfd) {
    char film_id[255];
    char cinema_id[255];
    char room_id[255];
    char start_datetime[255];
    char message[2048];

    printf("\n=== ADD SHOW TIME ===\n");

    // 1. Show available films 
    memset(message, 0, sizeof(message));
    makeShowFilmMessage(message);
    sendMessage(sockfd, message);

    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if (result != FIND_FILM_SUCCESS && result != NO_FILMS) {
        printf("Error loading films!\n");
        return;
    }
    if (result == NO_FILMS) {
        printf("No films available!\n");
        return;
    }

    printf("\nAvailable Films: \n");
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }
    printf("Enter film ID: ");
    fgets(film_id, sizeof(film_id), stdin);
    film_id[strcspn(film_id, "\n")] = 0;

    // 2. Show available cinemas
    memset(message, 0, sizeof(message));
    makeShowCinemaMessage(message);
    sendMessage(sockfd, message);

    result = receive_response(sockfd, &reply);
    if (result != BROWSE_THEATER_SUCCESS && result != NO_CINEMAS) {
        printf("Error loading cinemas!\n");
        return;
    }
    if (result == NO_CINEMAS) {
        printf("No cinemas available!\n");
        return;
    }

    printf("\nAvailable Cinemas: \n");
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }
    printf("Enter cinema ID: ");    
    fgets(cinema_id, sizeof(cinema_id), stdin);
    cinema_id[strcspn(cinema_id, "\n")] = 0;    

    // 3. Show rooms in selected cinema
    memset(message, 0, sizeof(message));
    makeShowRoomsByCinemaMessage(cinema_id, message);
    sendMessage(sockfd, message);

    result = receive_response(sockfd, &reply);
    if (result == INVALID_CINEMA) {
        printf("Invalid cinema ID!\n");
        return;
    }
    if (result == NO_ROOMS || result == FAILED_ROOMS) {
        printf("No rooms available in this cinema!\n");
        return;
    }
    if (result != VIEW_CHAIR_SUCCESS) {
        printf("Error loading rooms!\n");
        return;
    }

    printf("\nAvailable Rooms: \n");
    for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
        printf("%s\n", row_text);
    }
    printf("\nEnter room ID: ");
    fgets(room_id, sizeof(room_id), stdin);
    room_id[strcspn(room_id, "\n")] = 0;

    // 4. Show current showtimes in the selected room
    memset(message, 0, sizeof(message));
    makeShowShowtimesByRoomMessage(room_id, message);
    sendMessage(sockfd, message);

    result = receive_response(sockfd, &reply);
    if (result == SHOW_TIME_FAIL) {
        printf("\nNo showtimes in this room yet.\n");
    } else if (result == SHOW_SHOWTIME_SUCCESS) {
        printf("\nCurrent Showtimes in Room:\n");
        for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
            printf("%s\n", row_text);
        }
    }
    printf("Enter start time (YYYY-MM-DD HH:MM:SS): ");
    printf("Format example: 2025-12-11 14:30:00\n");
    fgets(start_datetime, sizeof(start_datetime), stdin);
    start_datetime[strcspn(start_datetime, "\n")] = 0;  

    // Validate datetime format 
    if (strlen(start_datetime) != 19) {
        printf("Invalid time format!\n");
        return;
    }
    // 6. Send to the server
    memset(message, 0, sizeof(message));
    makeAddShowtimeMessage(film_id, cinema_id, room_id, start_datetime, message);
    sendMessage(sockfd, message);

    // 7. Receive return result from the server
    result = receive_response(sockfd, &reply);
    if (result == ADD_SHOWTIME_SUCCESS) {
        printf("\nShowtime added successfully!\n");
    } else if (result == INVALID_FILM_ID) {
        printf("\nInvalid film ID!\n");
    } else if (result == DB_QUERY_ERROR) {
        printf("\nDatabase error!\n");
    } else if (result == INVALID_CINEMA_ID) {
        printf("\nInvalid cinema ID!\n");
    } else if (result == INVALID_ROOM_ID) {
        printf("\nInvalid room ID or room is not active!\n");
    } else if (result == ROOM_NOT_BELONG_CINEMA) {
        printf("\nRoom does not belong to the selected cinema!\n");
    } else if (result == INVALID_DATETIME_FORMAT) {
        printf("\nInvalid datetime format!\n");
    } else if (result == SCHEDULING_CONFLICT) {
        printf("\nScheduling conflict! There is another showtime in this room at that time.\n");
    } else {
        printf("\nFailed to add showtime!\n");
    }
}
/*-----END ADD SHOW TIME-----*/

/*----------END MANAGER--------*/

/*----------ADMIN MANAGEMENT--------*/

void handleShowAllUsers(int sockfd){
    char message[2048];
    
    printf("\n=== ALL USERS ===\n");
    
    memset(message, 0, sizeof(message));
    makeShowAllUsersMessage(message);
    sendMessage(sockfd, message);
    
    MovieResponse reply;
    int result = receive_response(sockfd, &reply);
    if(result == SHOW_ALL_USERS_SUCCESS){
        printf("%-5s %-20s %-20s %-10s\n", "ID", "Name", "Username", "Role");
        printf("---------------------------------------------------------------\n");
        for (char *row_text; (row_text = next_response_line(&reply)) != NULL;) {
            printf("%s\n", row_text);
        }
    } else {
        printf("\nFailed to retrieve user list!\n");
    }
}

void handleDeleteUser(int sockfd){
    char user_id[255];
    char message[1024];
    
    printf("\n=== DELETE USER ===\n");
    printf("Enter user ID to delete: ");
    fgets(user_id, sizeof(user_id), stdin);
    user_id[strcspn(user_id, "\n")] = 0;
    
    memset(message, 0, sizeof(message));
    makeDeleteUserMessage(user_id, message);
    sendMessage(sockfd, message);
    
    int result = recvResult(sockfd);
    if(result == DELETE_USER_SUCCESS){
        printf("\nUser deleted successfully!\n");
    } else {
        printf("\nFailed to delete user!\n");
    }
}

void handleChangeUserRole(int sockfd){
    char user_id[255];
    char new_role[255];
    char message[1024];
    
    printf("\n=== CHANGE USER ROLE ===\n");
    printf("Enter user ID: ");
    fgets(user_id, sizeof(user_id), stdin);
    user_id[strcspn(user_id, "\n")] = 0;
    
    printf("Enter new role (0=Admin, 1=Manager, 2=User): ");
    fgets(new_role, sizeof(new_role), stdin);
    new_role[strcspn(new_role, "\n")] = 0;
    
    memset(message, 0, sizeof(message));
    makeChangeUserRoleMessage(user_id, new_role, message);
    sendMessage(sockfd, message);
    
    int result = recvResult(sockfd);
    if(result == UPDATE_USER_ROLE_SUCCESS){
        printf("\nUser role updated successfully!\n");
    } else {
        printf("\nFailed to update user role!\n");
    }
}

void handleRequestAdmin(int sockfd, char *username, char *message){
    (void)username;
    int admin_choice;
    do {
        viewAdmin();
        printf("Choice: ");
        scanf("%d", &admin_choice);
        clearKeyboardBuffer();
        
        switch(admin_choice){
            case 1: {
                handleShowAllUsers(sockfd);
                break;
            }
            case 2: {
                handleDeleteUser(sockfd);
                break;
            }
            case 3: {
                handleChangeUserRole(sockfd);
                break;
            }
            case 4: {
                handleLogout(sockfd, message);
                admin_choice = 0;
                break;
            }
            case 5: {
                char id[32], amount[32], request[96];
                printf("Customer ID: ");
                if (!fgets(id, sizeof(id), stdin)) return;
                if (!strchr(id, '\n')) {
                    clearKeyboardBuffer();
                    break;
                }
                printf("Simulated top-up amount (VND): ");
                if (!fgets(amount, sizeof(amount), stdin)) return;
                if (!strchr(amount, '\n')) {
                    clearKeyboardBuffer();
                    break;
                }
                id[strcspn(id, "\r\n")] = 0;
                amount[strcspn(amount, "\r\n")] = 0;
                snprintf(request, sizeof(request), "WALLET_TOPUP\r\n%s\r\n%s", id, amount);
                show_wallet_response(sockfd, request, WALLET_TOPUP_SUCCESS);
                break;
            }
            default: {
                printf("Invalid choice!\n");
                break;
            }
        }
    } while (admin_choice != 0);     
}



