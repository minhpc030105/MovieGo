# MovieGo - Cinema Booking System

Hệ thống đặt vé xem phim theo mô hình Client-Server, dùng Socket TCP, pthread và MySQL.

MovieGo hỗ trợ đặt nhiều ghế, thanh toán bằng ví giả lập, hoàn tiền và quản lý phim trên Console và Qt.

| Lệnh | Mô tả | Mã kết quả |
|---|---|---|
| `REGISTER` | Đăng ký tài khoản (vai trò User) | 1020 / 2021 |
| `LOGIN` | Đăng nhập theo 3 vai trò User, Manager, Admin | 1010, 1011, 1012 / 2011, 2012 |
| `LOGOUT` | Đăng xuất | 1030 |
| `CHANGE_PASSWORD` | Đổi mật khẩu | 1110 / 2110 |
| `SHOW_SEATS` | Sơ đồ ghế 3 trạng thái (AVAILABLE/HELD/BOOKED) | 1080 |
| `BOOK_TICKETS` | Giữ 1-10 ghế trong 10 phút | 1210 / 3032, 3037 |
| `PAY_BOOKING` | Thanh toán bằng ví nội bộ | 1220 / 3033, 3034, 3035 |
| `CANCEL_BOOKING` | Hủy đơn chưa thanh toán | 1230 / 3036, 3038 |
| `WALLET_BALANCE`, `VIEW_PAYMENTS` | Xem số dư và lịch sử ví của mình | 1250, 1251 |
| `WALLET_TOPUP`, `WALLET_WITHDRAW` | Admin nạp tiền giả lập cho khách, khách rút từ ví của mình | 1252, 1253 |
| `REFUND_BOOKING` | Hủy toàn bộ đơn đã thanh toán từ một mã vé, hoàn tiền trước giờ chiếu ít nhất 2 giờ | 1254 / 3040 |

Một tài khoản chỉ đăng nhập được ở một nơi. Khi client ngắt kết nối đột ngột, server tự đăng xuất tài khoản đó.

## Yêu cầu

Linux hoặc WSL2, GCC, MySQL Server 5.7+, `libmysqlclient-dev`.

## Cài đặt Database

### Cách 1: Khởi tạo toàn diện từ đầu (Khuyên dùng)
```bash
mysql -u root -p < db/booking_v2.sql
```
*(Lệnh này tự động tạo database `booking`, tạo toàn bộ 11 bảng chuẩn hóa và seed đầy đủ dữ liệu phòng, ghế, phim, suất chiếu cùng 3 tài khoản mẫu đã băm PBKDF2).*

### Cách 2: Khởi tạo cơ bản
```bash
mysql -u root -p < db/booking.sql
mysql -u root -p booking < db/data.txt
```

### Cách 3: Nâng cấp database đã có dữ liệu (Giữ nguyên dữ liệu cũ)
Nếu máy bạn đã có CSDL `booking` từ trước và muốn giữ nguyên dữ liệu:
```bash
mysql -u root -p booking < db/upgrade_v2.sql
mysql -u root -p booking < db/upgrade_week7.sql   # thêm showtimes.price (tuần 7)
mysql -u root -p booking < db/upgrade_week8.sql   # thêm loại giao dịch WITHDRAW
```

Thông tin kết nối CSDL nằm trong `db/connect.h`.

Nếu database đã chạy tuần 7, chỉ cần chạy `upgrade_week8.sql`. Script giữ các giao dịch ví đã có.

## Biên dịch và chạy

```bash
make clean
make all
./server_out 8080                 # tối đa 1000 client cùng lúc (mặc định); đổi: ./server_out 8080 <số>, 0 = không giới hạn
./client_out 127.0.0.1 8080
```

Tài khoản mẫu (Mật khẩu mặc định: `123456`):
- Admin: `admin` / `123456`
- Manager: `manager` / `123456`
- User: `user` / `123456` (Số dư ví ban đầu: 500.000đ)

## Kiểm thử tuần 8

Dùng database thử nghiệm khởi tạo từ `db/booking_v2.sql`. Kịch bản tạo tài khoản và vé.

```bash
./server_out 8080 120
python3 tests/test_week8.py --port 8080
```

Kịch bản kiểm tra quyền nạp ví, rút tiền, hoàn toàn bộ đơn và 100 khách chạy đồng thời. Có 50 khách tranh một ghế và 50 khách đặt các ghế riêng ở suất khác. Kết quả mong đợi là 51 giao dịch thành công và 49 phản hồi `SEAT_TAKEN`. Truyền `--near-showtime ID` để kiểm tra suất thử bắt đầu trong vòng hai giờ.
