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

Linux hoặc WSL2, GCC, MySQL Server 5.7+, thư viện phát triển MySQL và OpenSSL. Xem phần giao diện Qt bên dưới để cài thêm công cụ build và kiểm tra môi trường đồ họa.

## Cài đặt Database

### Cách 1: Khởi tạo toàn diện từ đầu (Khuyên dùng)
```bash
mysql -u root -p < db/booking_v2.sql
```
Script xóa database `booking` nếu đã tồn tại, sau đó tạo lại bảng và dữ liệu mẫu. Nếu cần giữ dữ liệu, dùng cách nâng cấp ở bên dưới.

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

## Chạy server và Console

Sau khi MySQL đã chạy, database đã sẵn sàng và thông tin trong `db/connect.h` đã đúng, chạy các lệnh sau từ thư mục gốc MovieGo.

```bash
make all
./server_out 8080                 # tối đa 1000 client cùng lúc (mặc định); đổi: ./server_out 8080 <số>, 0 = không giới hạn
```

Giữ server chạy và dùng terminal thứ hai để mở Console trên cùng máy.

```bash
./client_out 127.0.0.1 8080
```

Tài khoản mẫu (Mật khẩu mặc định: `123456`):
- Admin: `admin` / `123456`
- Manager: `manager` / `123456`
- User: `user` / `123456` (Số dư ví ban đầu: 500.000đ)

## Biên dịch và chạy giao diện Qt

### Điều kiện chạy

- Máy mở cửa sổ cần **Ubuntu có desktop** hoặc **Windows chạy Ubuntu WSL2 có WSLg**. Nếu server nằm trên máy Ubuntu chỉ truy cập qua SSH, bạn có thể chạy server ở đó và mở Qt trên máy của mình.
- Client Qt cần Qt 5 Widgets, Qt Concurrent, `qmake` và thư viện phát triển MySQL để liên kết khi build. Dịch vụ MySQL chỉ cần chạy trên máy mà server MovieGo dùng để kết nối cơ sở dữ liệu.
- Server MovieGo phải chạy và client phải kết nối được đến **địa chỉ IPv4 và cổng TCP** của server. Cửa sổ chính chỉ mở sau khi kết nối thành công. Dùng bản client và server cùng phiên bản.

### Cài công cụ và build trên Ubuntu

Chạy trong Ubuntu desktop hoặc terminal Ubuntu WSL. Nếu build và chạy cả server trên máy này, `libssl-dev` cũng cần cho server.

```bash
sudo apt update
sudo apt install build-essential qt5-qmake qtbase5-dev default-libmysqlclient-dev libssl-dev
```

Từ thư mục gốc MovieGo, tạo thư mục build riêng và gọi trực tiếp `qmake` của Qt 5.

```bash
mkdir -p build-qt
cd build-qt
/usr/lib/qt5/bin/qmake ../client_qt/client_qt.pro && make -j"$(nproc)"
```

File chạy là `build-qt/client_qt` tính từ thư mục gốc MovieGo.

### Mở giao diện

Nếu server chạy trong cùng môi trường Ubuntu với client, dùng địa chỉ `127.0.0.1` khi chạy từ `build-qt`.

```bash
./client_qt 127.0.0.1 8080
```

Nếu server chạy trên máy Ubuntu qua SSH, giữ `./server_out 8080` chạy trên máy đó. Sau đó chạy lệnh dưới đây **trong Ubuntu desktop hoặc Ubuntu WSL của máy bạn**, từ thư mục `build-qt` vừa build trên máy này. Thay `192.168.56.10` bằng IPv4 của server nếu khác.

```bash
./client_qt 192.168.56.10 8080
```

Nếu repo nằm ở `D:\MovieGo` và bạn đã build bằng WSL, PowerShell có thể mở ứng dụng bằng lệnh sau.

```powershell
wsl -d Ubuntu -- /mnt/d/MovieGo/build-qt/client_qt 192.168.56.10 8080
```

### Lỗi thường gặp

| Thông báo | Cách xử lý |
|---|---|
| `qmake: could not find a Qt installation` | Cài lại các gói Qt 5 ở trên nếu còn thiếu, rồi dùng `/usr/lib/qt5/bin/qmake`. |
| `client_qt: No such file or directory` | Kiểm tra file được tạo sau khi build và dùng đường dẫn của đúng máy. `/mnt/d/MovieGo` là đường dẫn ổ D trong WSL của máy Windows. |
| `could not connect to display` hoặc lỗi plugin `xcb` kèm thông báo này | Mở client từ terminal Ubuntu desktop hoặc Ubuntu WSL có WSLg. Phiên SSH thường không có màn hình đồ họa và cần X11 forwarding nếu muốn mở Qt từ xa. |
| `Failed to connect to server!` | Kiểm tra `server_out` vẫn chạy, IP và cổng nhập đúng. Trên máy server, dùng `ss -ltn 'sport = :8080'` để kiểm tra cổng 8080. Nếu chạy khác máy, kiểm tra đường mạng và quyền truy cập cổng TCP. |

## Kiểm thử tuần 8

Dùng database thử nghiệm khởi tạo từ `db/booking_v2.sql`. Kịch bản tạo tài khoản và vé.

```bash
./server_out 8080 120
python3 tests/test_week8.py --port 8080
```

Kịch bản kiểm tra quyền nạp ví, rút tiền, hoàn toàn bộ đơn và 100 khách chạy đồng thời. Có 50 khách tranh một ghế và 50 khách đặt các ghế riêng ở suất khác. Kết quả mong đợi là 51 giao dịch thành công và 49 phản hồi `SEAT_TAKEN`. Truyền `--near-showtime ID` để kiểm tra suất thử bắt đầu trong vòng hai giờ.
