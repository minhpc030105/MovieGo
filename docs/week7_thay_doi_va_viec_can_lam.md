# Tuần 7: thay đổi so với kế hoạch sprint, cách chạy test, kế hoạch tuần 7 – 9

Trạng thái mã nguồn mô tả ở đây: nhánh `feature/booking-payment-week7` gồm `week7_booking.patch`, `week7_fix_clients.patch` và `week7_client_cap.patch` (giới hạn client). "Kế hoạch" nghĩa là `ke_hoach_sprint_moviego_2.pdf`.

## 1. Thay đổi so với kế hoạch sprint

### 1.1 Chỗ code khác với kế hoạch (có chủ đích)

| # | Nội dung | Kế hoạch ghi | Hiện tại | Lý do |
|---|---|---|---|---|
| 1 | Số client tối đa | Trần 120 client online (Cao Anh, tuần 7) | `./server_out <port> [max_clients]`, mặc định **1000**, `0` = không giới hạn. Client vượt trần nhận khung `3031` rồi bị đóng. Server tự nâng giới hạn file descriptor và cảnh báo nếu thiếu | Giáo viên yêu cầu giới hạn đến từ phần cứng, không từ phần mềm. Số này đổi được và phải có số đo trong báo cáo. VM đang có `ulimit -n` 524288 |
| 2 | Hàng đợi kết nối | Không nêu | `listen` backlog 20 lên **512**. `accept()` gặp hết fd/bộ nhớ thì chờ 10 ms rồi tiếp tục (trước đây thoát cả server) | Đợt 500 đến 1000 client kết nối cùng lúc không bị rớt |
| 3 | Ai mượn kết nối pool | Sơ đồ: dispatcher không chạm CSDL, mỗi transaction mượn một kết nối | Tuần 6: dispatcher mượn một kết nối cho mỗi request. Với `BOOK_TICKET`, `BOOK_TICKETS`, `PAY_BOOKING`, `CANCEL_BOOKING` (cờ `OWN_DB`), dispatcher chỉ mượn để kiểm tra vai trò rồi trả ngay; handler tự mượn sau khi lấy khóa | Chờ khóa mà đang giữ kết nối sẽ làm cạn pool 10 kết nối |
| 4 | Khóa suất chiếu | Chỉ `SELECT id FROM showtimes WHERE id = ? FOR UPDATE` | Giữ nguyên `FOR UPDATE` và `UNIQUE(showtime_id, seat_id)`, **thêm** khóa trong tiến trình (256 khóa, `showtime_id % 256`, chờ tối đa 30 giây). Thứ tự: khóa, mượn kết nối, transaction, trả kết nối, mở khóa | 100 client cùng một suất chỉ dùng 1 kết nối, suất khác không bị `SERVER_BUSY`. Mô phỏng pool 10: khóa trước thì 0/100 thất bại; mượn kết nối trước thì có timeout |
| 5 | `SERVER_BUSY` | Hết pool sau 2 giây | Vẫn 2 giây cho pool. Thêm hai nguồn: không lấy được khóa suất chiếu sau 30 giây, và server đã đủ client tối đa | Chờ khóa là xếp hàng trong server, không giữ kết nối |
| 6 | Khóa trong `PAY_BOOKING` | Chỉ `BOOK_TICKETS` khóa suất | `PAY_BOOKING` cũng lấy khóa suất chiếu. `CANCEL_BOOKING` không lấy | Thanh toán và giữ ghế mới trên cùng suất không được xen kẽ |
| 7 | Giá vé | Phần 3 không có cột giá; yêu cầu server tự tính `total_amount` | Thêm `showtimes.price DECIMAL(10,2) NOT NULL DEFAULT 80000 CHECK (price > 0)` trong `booking_v2.sql` và `db/upgrade_week7.sql`. `ADD_SHOWTIME` chưa nhận giá, dùng mặc định | Không có nguồn giá thì server không thể tự tính tiền |
| 8 | Kiểm tra ghế khi giữ | Một câu `UNION ... IN (?, ?, ?)` | Mỗi ghế một câu `EXISTS(tickets UNION ALL booking_seats PENDING chưa hết hạn)`, tối đa 10 câu. Chèn `booking_seats` từng ghế bằng `INSERT ... SELECT` có kiểm tra ghế thuộc phòng của suất (lỗi `3037`) | Số ghế thay đổi 1 đến 10 mà prepared statement cần số tham số cố định |
| 9 | Tính tiền và mã đơn | `total_amount` do server tính | `showtimes.price * số ghế` ngay trong `INSERT ... SELECT`; mã đơn lấy bằng `LAST_INSERT_ID()` | Không tin dữ liệu client; không đoán mã đơn bằng truy vấn khác |
| 10 | Chi tiết `PAY_BOOKING` | Trừ ví `balance - ?` với số tiền truyền vào; trùng ghế dựa vào UNIQUE | Trừ ví bằng `UPDATE users JOIN bookings` đọc số tiền từ chính đơn. Kiểm tra trùng vé bằng một câu SELECT trước khi phát vé (UNIQUE vẫn là lớp cuối). Phản hồi `BOOKING\|id\|PAID\|total\|số_dư_sau` | Không phụ thuộc việc đọc mã lỗi MySQL sau khi đóng statement |
| 11 | `SHOW_SEATS` | Trả 3 trạng thái | Trả **mọi** ghế: `SEAT\|id\|A-1\|AVAILABLE/HELD/BOOKED`. Mã `3020` không còn dùng; phòng không có ghế trả `3010` | Đổi giao thức so với tuần 6, đã sửa client Console và Qt (chỉ cho chọn ghế `AVAILABLE`) |
| 12 | `BOOK_TICKET` (1 ghế) | Được thay bởi `BOOK_TICKETS` | Giữ lại, dùng cùng khóa và cùng quy tắc ghế trống | Để client tuần 6 vẫn chạy. Xóa ở tuần 8 khi client đã chuyển |
| 13 | Luồng sweeper | Minh viết SQL, Cao Anh tạo luồng trong `main` | `sweeper_cancel_expired()` và `sweeper_start()` đều trong `sweeper.c`; `main` chỉ gọi `sweeper_start()`. Mỗi lượt (10 giây) mượn một kết nối pool rồi trả | Không giữ kết nối riêng khi ngủ. Ghế hết hạn vẫn coi là trống ngay, không chờ sweeper |

### 1.2 Phần bổ sung ngoài kế hoạch

- **Mã kết quả mới:** `1210` BOOK_TICKETS_SUCCESS, `1220` PAY_BOOKING_SUCCESS, `1230` CANCEL_BOOKING_SUCCESS, `3036` BOOKING_NOT_FOUND, `3037` INVALID_SEAT_LIST, `3038` BOOKING_NOT_PENDING. Các mã `3031` đến `3035` đã có từ tuần 6, nay được phát thật.
- **Test mới:** `tests/test_booking_lock.c`, `tests/test_client_limit.c` (không cần CSDL), `tests/test_week7_booking.py`, `tests/test_client_cap.py` (cần server).
- **Tài liệu:** `docs/protocol.md` có các lệnh và mã mới; `.gitignore` thêm `*_out` (file nhị phân test); README ghi cách đặt giới hạn client.
- **Nguyên tắc 1 (mục 1.1 của kế hoạch) "zero-malloc":** handler không tự `malloc`, nhưng hàm `stmt_select` cấp phát bảng kết quả và handler giải phóng bằng `free_stmt_rows`.

### 1.3 Việc kế hoạch giao cho tuần 7 mà chưa xong

| Người | Việc còn lại | Ghi chú |
|---|---|---|
| Hưng | Prepared statements cho `handle_view_tickets`, `handle_ticket_detail` (`booking.c` còn dùng `select_rows`) | Lỗi 6 chưa hoàn tất |
| Hưng | Bỏ nhánh so sánh mật khẩu thuần văn bản trong `queryUser.c` (2 chỗ) | Lỗi 7 chưa hoàn tất |
| Hưng | Rà soát transaction | `db_pool_release()` không tự ROLLBACK; mọi nhánh lỗi phải ROLLBACK trước khi trả |
| Cao Anh | Server trả lời `PING` | Qt đã gửi `PING` mỗi 60 giây, server đang trả `INVALID_REQUEST` nên Qt tự tắt keepalive |
| Trang | Console: chọn nhiều ghế, thanh toán ví, hủy đơn; bắt đầu sơ đồ ghế Qt | Xem mục 3 |
| Cả nhóm | Chạy test trên CSDL thật | Các transaction mới chưa chạy trên MySQL thật; làm theo mục 2 |

Chưa làm và chưa nằm trong kế hoạch tuần 7 (để quyết định ở tuần 8): chỉ mục `(status, expires_at)` cho sweeper, giới hạn số đơn `PENDING` mỗi người, chặn đặt suất đã chiếu, phân biệt "không tìm thấy" với lỗi CSDL trong `PAY_BOOKING`.

## 2. Cách chạy các file test

Điều kiện: Linux (đã thử Ubuntu), `gcc`, `make`, `libmysqlclient-dev`, OpenSSL dev, MySQL hoặc MariaDB đang chạy với tài khoản trong `db/connect.h` (`root` / `123456`, CSDL `booking`). File nhị phân test kết thúc bằng `_out` và đã được `.gitignore`.

**Cài lại CSDL từ đầu** (xóa sạch dữ liệu cũ, dùng trước mỗi lần chạy test ghi dữ liệu):
```bash
mysql -u root -p < db/booking_v2.sql
```
CSDL đã có từ trước và muốn giữ dữ liệu: `mysql -u root -p booking < db/upgrade_v2.sql` rồi `mysql -u root -p booking < db/upgrade_week7.sql`.

### 2.1 Test không cần CSDL và không cần server
| Lệnh | Kiểm tra gì | Kết quả đúng |
|---|---|---|
| `make test_booking_lock && ./test_booking_lock_out` | Bộ đọc danh sách ghế, khóa suất chiếu loại trừ lẫn nhau, mô phỏng pool 10 kết nối với 100 client trên một suất và 30 client trên suất khác | `ALL BOOKING LOCK TESTS PASSED`. Dòng mô phỏng: khóa trước thì thất bại 0/100 và 0/30; mượn kết nối trước thì có timeout |
| `make test_client_limit && ./test_client_limit_out` | Trần client dưới 5000 luồng tranh nhau (đúng 1000 vào), cap `0` = không giới hạn, client vượt trần nhận `3031` và đóng sạch | `ALL CLIENT LIMIT TESTS PASSED` |
| `make test_security && ./test_security_out` | Băm mật khẩu PBKDF2 và salt | Chạy hết, không assert nào lỗi |

### 2.2 Test cần MySQL đang chạy (chưa cần server)
| Lệnh | Ghi chú |
|---|---|
| `make test_c_modules && ./test_c_modules_out` | Prepared statements và bảo mật. Kết nối `127.0.0.1`, `root`, `123456`, CSDL `booking` |
| `make test_db_pool && ./test_db_pool_out` | Pool kết nối với 12 luồng |
| `make tests` | Build tất cả test C ở trên (không tự chạy) |

### 2.3 Test tự dựng môi trường riêng
```bash
python3 tests/test_week6.py
```
Tự biên dịch, tự khởi động một MariaDB tạm (cần `mariadb-install-db`, `mariadbd`) và server, nên **không đụng vào CSDL thật**. Dùng để kiểm tra hồi quy luồng tuần 6 (gồm `BOOK_TICKET` cũ và `SHOW_SEATS` 3 trạng thái) mỗi lần merge. Các lệnh `BOOK_TICKETS`, `PAY_BOOKING`, `CANCEL_BOOKING` được kiểm tra ở mục 2.4.

### 2.4 Test cần server đang chạy trên CSDL thật
Mở hai terminal.
```bash
# Terminal 1: server (cap mặc định 1000 client)
make clean && make all
./server_out 8080
```
```bash
# Terminal 2
python3 tests/regression_test.py --port 8080          # chỉ đọc, không đổi dữ liệu

python3 tests/test_week7_booking.py --port 8080 --showtime 1 --other-showtime 4
```
`test_week7_booking.py` **ghi dữ liệu** (đặt ghế, thanh toán, đăng ký tài khoản `w7load...`), nên cài lại CSDL (`booking_v2.sql`) trước mỗi lần chạy lại. Nội dung kiểm tra:
- đủ 3 trạng thái ghế; danh sách ghế sai bị từ chối `3037`; ghế của phòng khác bị `3037`; suất không tồn tại `3019`;
- giữ 2 ghế (`1210`), cả đơn bị từ chối khi có một ghế đã giữ (`3032`), hủy (`1230`), hủy lần hai (`3038`), thanh toán đơn đã hủy (`3034`);
- thanh toán thành công (`1220`), thanh toán lần hai (`3033`, không trừ tiền lần nữa), `BOOK_TICKET` cũ không lấy được ghế đã bán;
- phần chính: `--clients` client (mặc định **500**) tranh **một ghế** cùng lúc cộng 20 client đặt ghế khác ở suất khác. Kết quả đúng: **đúng 1 người `1210`, còn lại `3032`, không có `3031`**, suất khác không bị chặn.

Tùy chọn: `--clients N` (N cộng 20 phải không vượt trần server), `--server-cap` (mặc định 1000, dùng để báo lỗi sớm), `--timeout`. Mỗi tài khoản chỉ đăng nhập được một nơi nên script tự đăng ký `N + 20` tài khoản `w7load000...`. Nếu số liệu cuối chạm 30 giây chờ khóa, tăng `SHOWTIME_LOCK_TIMEOUT_SEC` trong `server/headers/booking_lock.h`.

### 2.5 Test giới hạn client
```bash
./server_out 8080 5                                    # Terminal 1: trần nhỏ để dễ thấy
python3 tests/test_client_cap.py --port 8080 --cap 5   # Terminal 2: không đổi dữ liệu
```
Kết quả đúng: 5 client đầu được phục vụ, client thứ 6 trở đi nhận `3031` rồi bị đóng, đóng bớt 2 client thì kết nối mới được nhận lại. Sau đó khởi động lại server bằng `./server_out 8080`.

## 3. Kế hoạch tuần 7 – 9

Quy tắc nhóm giữ nguyên: không push thẳng `main`, mỗi PR có ít nhất một người review trong 24 giờ, họp nhanh vào thứ Tư và Chủ nhật. Việc của Minh ở tuần 7 đã xong, nên không còn việc nào giao cho Minh trong tuần 7. Việc của Trang được giữ nhẹ nhất mỗi tuần.

### Tuần 7 (đến 29/11): phần còn lại

**Mốc nghiệm thu:** Console chọn 3 ghế, thanh toán trừ ví, sinh 3 vé; hai client tranh cùng một ghế thì bên sau nhận `SEAT_TAKEN`. Việc nào không kịp thì chuyển sang đầu tuần 8 và báo trong buổi họp Chủ nhật.

- **Minh:** không có việc mới. Chỉ review PR theo quy tắc 24 giờ.
- **Cao Anh**
  - Review `dispatch.c` (cờ `OWN_DB`), `server.c` (`sweeper_start()`, giới hạn client) và `week7_client_cap.patch`.
  - Thêm lệnh `PING` vào `command_table` (mọi vai trò đã đăng nhập), trả một mã thành công, đề xuất `1300`, ghi vào `lib/resultCodes.h` và `docs/protocol.md`. Qt đã có sẵn `QTimer` gửi `PING`.
- **Hưng**
  - Xác nhận cột `showtimes.price` và chạy `upgrade_week7.sql`.
  - Chuyển `handle_view_tickets`, `handle_ticket_detail` sang prepared statement; bỏ so sánh mật khẩu thuần văn bản trong `queryUser.c`.
  - Rà soát mọi transaction: nhánh lỗi nào cũng ROLLBACK trước khi trả kết nối; quyết định có thêm ROLLBACK an toàn vào `db_pool_release()` hay không.
  - Chạy mục 2.4 trên máy nhóm và báo kết quả vào PR.
- **Trang (nhẹ nhất)**
  - Console: dùng `BOOK_TICKETS` (nhập `12,13,14`), sau đó hỏi thanh toán hoặc hủy theo `booking_id`; hiển thị mã lỗi mới.
  - Đọc lại `docs/protocol.md` và báo lỗi sai.

### Tuần 8 (30/11 – 06/12): hoàn thiện Qt và kiểm thử tải

**Mốc 06/12:** demo giữa kỳ đủ 3 vai trò trên Console và Qt; bài kiểm thử nhiều client đạt 100%.

- **Minh**
  - `VIEW_PAYMENTS` (lịch sử giao dịch ví) và lệnh xem số dư.
  - Hủy vé đã mua (mục 3.1.C của kế hoạch): đổi đơn sang `CANCELLED`, xóa dòng trong `tickets`, hoàn tiền vào ví và ghi `REFUND`, chỉ khi còn từ 2 giờ trước giờ chiếu.
  - Lệnh Admin cộng tiền giả lập vào ví (`TOPUP`).
  - Xóa `BOOK_TICKET` cũ khi Console và Qt đã chuyển sang `BOOK_TICKETS`.
  - Quyết định cùng nhóm: chặn đặt suất đã chiếu, giới hạn số đơn `PENDING` mỗi người, chỉ mục `(status, expires_at)`.
- **Cao Anh**
  - Biến `test_week7_booking.py` thành script tải đầy đủ: đăng nhập, duyệt phim, xem ghế, đặt, trả tiền, với 500 rồi 1000 client (không vượt trần).
  - Kiểm tra không `3031` ở suất đông, không vé trùng (`SELECT showtime_id, seat_id, COUNT(*) FROM tickets GROUP BY 1,2 HAVING COUNT(*) > 1` phải rỗng), pool không nghẽn.
  - Đo và ghi số liệu cho báo cáo: thời gian hoàn thành, số fd, bộ nhớ trên mỗi luồng; thử 1100 client với trần 1000 để thấy `3031`.
- **Hưng**
  - Rà soát ràng buộc Manager/Admin (xung đột lịch chiếu, không cho xóa user đang có vé).
  - Thử tấn công nội bộ: SQL injection, tài khoản thường gọi lệnh Admin.
  - Kiểm tra pool tự phục hồi khi ngắt kết nối MySQL; đặt `innodb_lock_wait_timeout`.
  - Qt: màn hình lịch sử vé đã mua kèm nút Hủy vé (dùng lệnh của Minh).
- **Trang (nhẹ nhất)**
  - Qt: sơ đồ ghế 4 màu (trắng trống, vàng đang giữ, đỏ đã bán, xanh đang chọn), đồng hồ đếm ngược 10:00 sau khi giữ ghế, hiển thị số dư ví.
  - Chụp ảnh màn hình mốc để báo cáo thấy giao diện thay đổi theo tuần.

### Tuần 9 (07/12 – 13/12): đóng băng mã nguồn

**Mốc 13/12:** đóng băng mã nguồn, gắn tag `v1.0`.

- **Cả nhóm:** sửa các lỗi phát hiện ở tuần 8, chạy lại toàn bộ test ở mục 2.
- **Minh**
  - Dọn mã nguồn, comment chuẩn cho các hàm đặt vé, thanh toán, hủy vé.
  - Viết phần giao dịch và khóa của báo cáo kỹ thuật, sửa Báo cáo 2: mục 2.2 (pool thay cho mỗi luồng một kết nối) và mục 2.3 (không còn `END`).
- **Cao Anh**
  - Tùy chọn: so sánh `poll()` + thread pool với mô hình mỗi client một luồng để lấy số liệu.
  - Viết phần mạng của báo cáo: vì sao trần client là 1000, số đo, trả lời "vì sao không một luồng".
- **Hưng**
  - Cài đặt sạch trên máy ảo Ubuntu theo `README.md`.
  - Viết phần CSDL và bảo mật của báo cáo; chốt phần thanh toán là ví nội bộ (không phải VNPAY) trong báo cáo.
- **Trang (nhẹ nhất)**
  - Soạn kịch bản demo từng bước và quay sẵn video dự phòng.
