#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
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

void handleRequestUser(int sockfd, char *username, char *message) {
    int user_choice = -1;
    do {
        viewUser();
        printf("Choice: ");
        int scanned = scanf("%d", &user_choice);
        if (scanned == EOF) return;
        clearKeyboardBuffer();
        if (scanned != 1) continue;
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
        }
    } while (user_choice != 0);
}

void handleLogout(int sockfd, char *message){
    makeLogoutMessage(message);
    sendMessage(sockfd, message);
    recvResult(sockfd);
    printf("You have been successfully logged out!!\n");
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
#define MAX_BOOKING_SEATS 10
#define MAX_SEAT_ROWS (MAX_RESP_BUF_SIZE / (sizeof("SEAT|1|A-1|AVAILABLE") - 1))

static void printBookingError(const char *command, int result) {
    const char *reason;
    switch (result) {
        case -1: reason = "Connection or response error"; break;
        case INVALID_REQUEST: reason = "Invalid request"; break;
        case INVALID_SHOWTIME: reason = "Showtime not found"; break;
        case NO_SEATS:
        case NO_SEATS_AVAILABLE: reason = "No seats available"; break;
        case CANT_LOAD_SEATS: reason = "Could not load seats"; break;
        case DB_QUERY_ERROR: reason = "Database error"; break;
        case AUTH_REQUIRED: reason = "Login required"; break;
        case PERMISSION_DENIED: reason = "Permission denied"; break;
        case RESPONSE_TOO_LARGE: reason = "Response too large"; break;
        case SERVER_BUSY: reason = "Server busy, try again later"; break;
        case SEAT_TAKEN: reason = "A seat was taken. Refresh the seat list before booking again"; break;
        case PAY_ALREADY_DONE: reason = "Booking already paid"; break;
        case BOOKING_EXPIRED: reason = "Booking expired or was cancelled"; break;
        case NOT_ENOUGH_BALANCE: reason = "Insufficient wallet balance"; break;
        case BOOKING_NOT_FOUND: reason = "Booking not found"; break;
        case INVALID_SEAT_LIST: reason = "Invalid seat list"; break;
        case BOOKING_NOT_PENDING: reason = "Booking is no longer pending"; break;
        default: reason = "Unexpected result"; break;
    }
    printf("%s failed (%d). %s.\n", command, result, reason);
}

static int bookingRequest(int sockfd, const char *request, MovieResponse *reply) {
    if (sendMessage(sockfd, request) < 0) return -1;
    return receive_response(sockfd, reply);
}

static int readPositiveId(const char *text, char **end) {
    if (*text < '0' || *text > '9') return 0;
    errno = 0;
    long id = strtol(text, end, 10);
    return errno == ERANGE || id <= 0 || id > INT_MAX ? 0 : (int)id;
}

static int splitFields(char *line, char **fields, size_t count) {
    for (size_t i = 0; i < count; i++) {
        fields[i] = strsep(&line, "|");
        if (!fields[i] || !*fields[i]) return 0;
    }
    return line == NULL;
}

static int parseBooking(MovieResponse *reply, char **fields, size_t count, const char *status) {
    if (!splitFields(next_response_line(reply), fields, count) ||
        next_response_line(reply) || strcmp(fields[0], "BOOKING") != 0 ||
        strcmp(fields[2], status) != 0) return 0;

    char *end;
    int id = readPositiveId(fields[1], &end);
    return id && !*end ? id : 0;
}

/* Returns -1 at EOF and 0 for a line that exceeds the input buffer. */
static int readBookingInput(const char *prompt, char *input, int size) {
    fputs(prompt, stdout);
    if (!fgets(input, size, stdin)) return -1;
    char *newline = strchr(input, '\n');
    if (newline) {
        *newline = '\0';
    } else if (!feof(stdin)) {
        clearKeyboardBuffer();
        return 0;
    }
    return 1;
}

static int parseSeatList(const char *input, int seats[MAX_BOOKING_SEATS]) {
    int count = 0;
    do {
        while (isspace((unsigned char)*input)) input++;
        char *end;
        int id = readPositiveId(input, &end);
        if (!id || count == MAX_BOOKING_SEATS) return 0;

        for (int i = 0; i < count; i++) {
            if (seats[i] == id) return 0;
        }
        seats[count++] = id;
        input = end;
        while (isspace((unsigned char)*input)) input++;
        if (*input == '\0') return count;
    } while (*input++ == ',');
    return 0;
}

static int seatsAreAvailable(const int *selected, int count, const int *available, size_t available_count) {
    for (int i = 0; i < count; i++) {
        size_t j = 0;
        while (j < available_count && available[j] != selected[i]) j++;
        if (j == available_count) {
            printf("Seat ID %d is unavailable in this showtime.\n", selected[i]);
            return 0;
        }
    }
    return 1;
}

static void resolveBooking(int sockfd, int booking_id, MovieResponse *reply) {
    for (;;) {
        puts("\n1. Pay booking\n2. Cancel booking\n3. Go back (leave booking pending)");
        char input[32];
        int read = readBookingInput("Choice: ", input, sizeof(input));
        if (read < 0) return;

        const char *choice = read ? input : "";
        while (isspace((unsigned char)*choice)) choice++;
        char *end;
        int action = readPositiveId(choice, &end);
        if (action) {
            while (isspace((unsigned char)*end)) end++;
            if (*end) action = 0;
        }
        if (action == 3) return;
        if (action != 1 && action != 2) {
            puts("Choose 1, 2, or 3.");
            continue;
        }

        const char *command = action == 1 ? "PAY_BOOKING" : "CANCEL_BOOKING";
        char request[64];
        snprintf(request, sizeof(request), "%s\r\n%d", command, booking_id);
        int result = bookingRequest(sockfd, request, reply);
        if (action == 1 && result == PAY_BOOKING_SUCCESS) {
            char *fields[5];
            if (parseBooking(reply, fields, 5, "PAID") == booking_id) {
                printf("Booking ID %d | Status %s | Total %s | Wallet balance %s\n",
                       booking_id, fields[2], fields[3], fields[4]);
            } else {
                printf("PAY_BOOKING returned success for request %d with an invalid response body.\n",
                       booking_id);
            }
            return;
        }
        if (action == 2 && result == CANCEL_BOOKING_SUCCESS) {
            printf("Booking ID %d cancelled. Seats released.\n", booking_id);
            return;
        }
        printBookingError(command, result);
        if (result != SERVER_BUSY && result != NOT_ENOUGH_BALANCE) return;
    }
}

static void holdBooking(int sockfd, char *showtime_id, MovieResponse *reply) {
    char request[512];
    makeShowSeatMessage(showtime_id, request);
    int result = bookingRequest(sockfd, request, reply);
    if (result != VIEW_CHAIR_SUCCESS) {
        printBookingError("SHOW_SEATS", result);
        return;
    }

    puts("\n=== SELECT SEATS ===");
    int available[MAX_SEAT_ROWS];
    size_t available_count = 0;
    for (char *line; (line = next_response_line(reply)) != NULL;) {
        char *fields[4];
        if (!splitFields(line, fields, 4) || strcmp(fields[0], "SEAT") != 0) continue;
        printf("ID: %-4s  Seat: %-8s %s\n", fields[1], fields[2], fields[3]);
        char *end;
        int id = readPositiveId(fields[1], &end);
        if (id && !*end && strcmp(fields[3], "AVAILABLE") == 0 &&
            available_count < MAX_SEAT_ROWS) available[available_count++] = id;
    }
    if (!available_count) {
        puts("No seats available!");
        return;
    }

    int seats[MAX_BOOKING_SEATS];
    int count;
    for (;;) {
        char input[256];
        int read = readBookingInput("Enter 1-10 AVAILABLE seat IDs (e.g. 12,13,14): ", input, sizeof(input));
        if (read < 0) return;
        count = read ? parseSeatList(input, seats) : 0;
        if (!count) {
            puts("Enter 1-10 distinct positive seat IDs separated by commas.");
            continue;
        }
        if (seatsAreAvailable(seats, count, available, available_count)) break;
    }

    char seat_csv[MAX_BOOKING_SEATS * 11];
    size_t used = 0;
    for (int i = 0; i < count; i++) {
        used += (size_t)snprintf(seat_csv + used, sizeof(seat_csv) - used,
                                 "%s%d", i ? "," : "", seats[i]);
    }

    snprintf(request, sizeof(request), "BOOK_TICKETS\r\n%s\r\n%s", showtime_id, seat_csv);
    result = bookingRequest(sockfd, request, reply);
    if (result != BOOK_TICKETS_SUCCESS) {
        printBookingError("BOOK_TICKETS", result);
        return;
    }

    char *fields[6];
    int booking_id = parseBooking(reply, fields, 6, "PENDING");
    if (!booking_id || strcmp(fields[5], seat_csv) != 0) {
        puts("BOOK_TICKETS returned success with an invalid response body.");
        return;
    }
    printf("Booking ID %d | Status %s | Seats held %d (%s) | Total %s | Expires at %s\n",
           booking_id, fields[2], count, fields[5], fields[3], fields[4]);
    resolveBooking(sockfd, booking_id, reply);
}

void handleBookTicket(int sockfd) {
    int choose;
    do{
        bookTicket();
        printf("Choice: ");
        int scanned = scanf("%d", &choose);
        if (scanned == EOF) return;
        clearKeyboardBuffer();
        if (scanned != 1) choose = -1;
        
        switch(choose){
            case 1:{
                char film_id[255];
                char cinema_id[255];
                char showtime_id[255];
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

                holdBooking(sockfd, showtime_id, &reply);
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
            default: {
                printf("Invalid choice!\n");
                break;
            }
        }
    } while (admin_choice != 0);     
}



