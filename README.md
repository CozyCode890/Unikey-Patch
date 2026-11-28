# Unikey-Patch

Bộ bản vá nhị phân và công cụ đi kèm cho **UniKey 4.6 RC2 x64** (build 230919, mã nguồn đóng). Dự án bổ sung phím tắt `Win+Space`, bộ icon V/E kiểu outline, CLI điều khiển trạng thái (`ukctl.exe`) và công cụ tự động bật/tắt theo ứng dụng (`ukapps.exe`) mà không can thiệp ghi bộ nhớ UniKey cho các tính năng mới.

## Mục lục

- [Tính năng](#tính-năng)
- [Cấu trúc thư mục](#cấu-trúc-thư-mục)
- [Cài đặt & build](#cài-đặt--build)
- [ukctl – Công cụ dòng lệnh](#ukctl--công-cụ-dòng-lệnh)
- [ukapps – Bật/tắt theo ứng dụng](#ukapps--bậttắt-theo-ứng-dụng)
- [Dùng với VS Code Vim](#dùng-với-vs-code-vim)
- [Vá nhị phân UniKey (Win+Space, icon)](#vá-nhị-phân-unikey-winspace-icon)
- [Giới hạn đã biết](#giới-hạn-đã-biết)
- [Ghi chú phát triển](#ghi-chú-phát-triển)
- [Giấy phép & ghi công](#giấy-phép--ghi-công)

## Tính năng

- **Vá nhị phân UniKey (`UniKeyNT.exe`)**: thay phím tắt chuyển chế độ V/E từ `Alt+Z` sang `Win+Space` và thay bộ icon khay V/E kiểu outline.
- **Điều khiển qua dòng lệnh (`ukctl.exe`)**: đọc, đặt, chuyển đổi trạng thái V/E và quản lý luật ứng dụng với thời gian thực thi khoảng 30 ms mỗi lần gọi (đo thực tế: 10 lần `get` ≈ 0,32 s).
- **Bật/tắt theo ứng dụng (`ukapps.exe`)**: tự động chuyển V/E hoặc ép tắt tiếng Việt theo từng tiến trình đang focus (tham khảo ý tưởng từ EVKey), kèm giao diện cấu hình.
- **Tương tác an toàn với UniKey đang chạy**:
  - `ukbridge` tìm cửa sổ `"UniKey MainWnd"`, dò mẫu lệnh máy trong `UniKeyNT.exe` và kiểm chứng bằng handle cửa sổ để **chỉ đọc** trạng thái V/E từ bộ nhớ tiến trình UniKey (không ghi bộ nhớ). Nếu chạy với bản UniKey khác không tương thích, công cụ báo lỗi rõ ràng thay vì làm hỏng UniKey.
  - Việc chuyển chế độ được thực hiện bằng cách gửi thông điệp tương đương cú click chuột trái lên icon khay của UniKey, nhờ đó UniKey tự thực thi logic chuyển chế độ (cập nhật icon, phát âm thanh nếu có...).

## Cấu trúc thư mục

```text
Unikey-Patch/
├── UniKeyNT.exe                     # UniKey 4.6 RC2 x64 đã vá (đọc keymap.txt cùng thư mục)
├── keymap.txt                       # Bảng phím Telex của UniKey
├── CMakeLists.txt                   # Cấu hình build CMake
├── patches/
│   ├── winspace/
│   │   └── patch_unikey_winspace.py # Script vá nhị phân Win+Space và chèn icon
│   └── icons/
│       ├── make-icons.ps1           # Sinh bộ icon V/E kiểu outline
│       ├── inject.ps1               # Chèn icon vào file exe
│       └── *.ico                    # 2 file icon V/E
├── src/
│   ├── common/                      # ukbridge (kết nối UniKey), appconfig (đọc/ghi ukapps.ini)
│   ├── ukctl/                       # Mã nguồn công cụ dòng lệnh ukctl.exe
│   └── ukapps/                      # Mã nguồn ukapps.exe (chạy nền + cửa sổ cài đặt)
├── scripts/
│   └── build.ps1                    # Script build bằng CMake + Ninja + MinGW GCC
├── docs/
│   └── vscode-vim.md                # Hướng dẫn dùng ukctl với VSCodeVim / Neovim
├── build/                           # Thư mục trung gian khi build (bị .gitignore)
└── bin/                             # Thư mục đầu ra chứa ukctl.exe, ukapps.exe, ukapps.ini (bị .gitignore)
```

## Cài đặt & build

Cài đặt toolchain (chỉ cần thực hiện một lần):

```powershell
scoop install mingw cmake ninja
```

Build và cài đặt:

```powershell
# Build vào thư mục build/
pwsh scripts/build.ps1

# Build và cài ukctl.exe, ukapps.exe vào bin/
# (tự dừng và khởi động lại ukapps nếu đang chạy)
pwsh scripts/build.ps1 -Install

# Các tùy chọn bổ sung: build sạch hoặc cấu hình Debug
pwsh scripts/build.ps1 -Clean -Config Debug -Install
```

Các file `.exe` được liên kết tĩnh, không cần DLL đi kèm.

## ukctl – Công cụ dòng lệnh

File thực thi: `bin\ukctl.exe`.

| Lệnh | Mô tả |
| --- | --- |
| `ukctl get` | In trạng thái hiện tại: `vn` hoặc `en` |
| `ukctl set <vn\|en>` | Đặt chế độ V/E (bí danh hỗ trợ: `v`, `e`, `on`, `off`, `1`, `0`) |
| `ukctl toggle` | Chuyển đổi qua lại V ↔ E và in ra chế độ mới |
| `ukctl status` | Hiển thị đường dẫn UniKey, PID, handle cửa sổ và chế độ hiện tại |
| `ukctl apps list` | Liệt kê các luật ứng dụng đang cấu hình |
| `ukctl apps add <exe> <vn\|en\|off>` | Thêm hoặc cập nhật luật cho `<exe>` |
| `ukctl apps remove <exe>` | Xóa luật của `<exe>` |
| `ukctl apps ui` | Mở cửa sổ cài đặt của `ukapps` |

**Mã thoát:**

- `0`: thành công.
- `1`: sai cú pháp lệnh.
- `2`: UniKey chưa chạy hoặc phiên bản không được hỗ trợ.
- `3`: thao tác thất bại.

## ukapps – Bật/tắt theo ứng dụng

`ukapps.exe` chạy nền không có icon khay riêng. Có thể điều khiển qua các tham số:

```powershell
# Mở cửa sổ cài đặt (hoặc dùng: ukctl apps ui)
bin\ukapps.exe

# Chạy nền không mở cửa sổ
bin\ukapps.exe --background

# Đọc lại cấu hình từ bin\ukapps.ini
bin\ukapps.exe --reload

# Dừng tiến trình ukapps đang chạy
bin\ukapps.exe --quit
```

### Giao diện cài đặt

Cửa sổ **"UniKey – Bật/tắt theo ứng dụng"** gồm:

- Ô chọn ứng dụng: chọn từ danh sách ứng dụng đang mở cửa sổ, gõ trực tiếp tên `.exe`, hoặc nhấn **"Duyệt..."**.
- Chọn chế độ và nút **"Thêm / Cập nhật"**.
- Danh sách luật (nhấn phím `Delete` hoặc nút **"Xóa"** để xóa).
- Dòng hiển thị trạng thái kết nối UniKey.
- Tùy chọn **"Khởi động cùng Windows"** (ghi vào `HKCU\...\Run` kèm tham số `--background`).
- Nút **"Dừng ukapps"**.

### Cơ chế áp dụng luật

- **3 chế độ luật:**
  - `vn`: tự động chuyển sang tiếng Việt khi ứng dụng được focus.
  - `en`: tự động chuyển sang tiếng Anh khi ứng dụng được focus.
  - `off`: loại trừ — luôn giữ tiếng Anh; nếu người dùng bật tiếng Việt thủ công, khoảng 150 ms sau sẽ tự chuyển lại sang tiếng Anh.
- **Chuyển đổi giữa các cửa sổ:** luật chỉ chạy khi chuyển sang ứng dụng khác; chuyển qua lại giữa các cửa sổ của cùng một ứng dụng vẫn giữ nguyên lựa chọn thủ công. Thanh taskbar, `Alt+Tab` và Start/Search được bỏ qua để không bị tính là đổi ứng dụng.
- **Ứng dụng không có luật:** nhường cho tính năng `PerAppMode` có sẵn của UniKey 4.6 (`HKCU\Software\PkLong\UniKey`, giá trị `PerAppMode=1`, lưu trạng thái theo tiến trình vào `uk_process_state.txt` cạnh `UniKeyNT.exe`). `ukapps` áp dụng luật trễ khoảng 80 ms sau khi đổi cửa sổ để luật luôn ghi đè thao tác khôi phục của UniKey.

### File cấu hình

Luật được lưu tại `bin\ukapps.ini`:

```ini
[Apps]
windowsterminal.exe=en
```

Nếu chỉnh sửa thủ công file này, chạy `bin\ukapps.exe --reload` để áp dụng ngay.

## Dùng với VS Code Vim

`ukctl.exe` cho phép VSCodeVim tự chuyển về tiếng Anh (`en`) khi thoát Insert mode và khôi phục lại bộ gõ trước đó khi vào lại Insert mode. Lưu ý không đặt luật `ukapps` cho `code.exe` khi sử dụng cách này để tránh xung đột. Xem hướng dẫn cấu hình chi tiết tại [docs/vscode-vim.md](docs/vscode-vim.md).

## Vá nhị phân UniKey (Win+Space, icon)

Repo đã kèm sẵn `UniKeyNT.exe` đã vá ở thư mục gốc (giữ tại đây để UniKey đọc đúng `keymap.txt` cùng thư mục). Để tự vá lại trên bản `UniKeyNT.exe` gốc (cần **thoát UniKey trước khi vá**):

```powershell
python patches/winspace/patch_unikey_winspace.py [đường_dẫn\UniKeyNT.exe ...]
```

Mặc định script sẽ vá `UniKeyNT.exe` ở gốc repo và tự động tạo bản sao lưu `.bak`. Bộ script sinh và chèn icon nằm trong `patches/icons/` (`make-icons.ps1`, `inject.ps1`).

## Giới hạn đã biết

- **Chỉ hỗ trợ UniKey x64**: không hoạt động với bản UniKey x86.
- **Quyền admin**: nếu `UniKeyNT.exe` đang chạy với quyền Administrator thì `ukctl.exe` và `ukapps.exe` cũng phải chạy với quyền Administrator.
- **Phụ thuộc cấu trúc nhị phân UniKey 4.6**: `ukbridge` đọc bộ nhớ dựa trên mẫu lệnh máy của UniKey 4.6 RC2 x64 (build 230919); các phiên bản/build khác có thể không được hỗ trợ và sẽ trả về mã lỗi rõ ràng.
- **`ukapps` không có icon khay**: việc mở giao diện cấu hình hoặc dừng tiến trình thực hiện qua tham số dòng lệnh hoặc `ukctl apps ui`.

## Ghi chú phát triển

Dự án này được thực hiện theo mô hình phối hợp 2 agent:

- **Claude Code (agent chính)**: đảm nhận các phần lõi kỹ thuật gồm dịch ngược giao tiếp nội bộ của UniKey 4.6, phát triển `ukbridge`, `ukctl`, `ukapps` và kiểm thử trực tiếp với tiến trình UniKey đang chạy.
- **Antigravity CLI (`agy`, agent phụ)**: đảm nhận các tác vụ phụ trợ và ngôn ngữ gồm tóm tắt cơ chế theo ứng dụng của EVKey từ tài liệu tiếng Việt, viết `scripts/build.ps1`, `.gitignore` và biên soạn bộ tài liệu tiếng Việt này.

Mọi thay đổi từ agent phụ đều được agent chính rà soát trước khi giữ lại trong repo.

## Giấy phép & ghi công

- **UniKey** © Phạm Kim Long. Mã nguồn UniKey GPL cũ ([hochanh/unikey-source](https://github.com/hochanh/unikey-source)) được dùng để tham khảo cấu trúc nội bộ.
- **EVKey** © Lâm Quang Minh ([lamquangminh/EVKey](https://github.com/lamquangminh/EVKey)) là nguồn tham khảo cho ý tưởng bật/tắt theo ứng dụng.
- Repository này chỉ chứa các bản vá và công cụ đi kèm cho UniKey 4.6 RC2 x64.
