# Nhật ký thay đổi

Mọi thay đổi đáng chú ý của dự án được ghi lại trong file này.

Định dạng theo [Keep a Changelog](https://keepachangelog.com/vi/1.1.0/), đánh version theo [Semantic Versioning](https://semver.org/lang/vi/).

> **Lưu ý về version:** số phiên bản ở đây là phiên bản của **bộ patch** (Unikey-Patch). UniKey bên trong luôn là **UniKey 4.6 RC2 (build 230919) của Phạm Kim Long**, không đổi qua các bản phát hành.
>
> Các tag `vX.Y.Z` từ `v1.0.0` đến `v2.2.0` trỏ tới các commit được ghi ở từng mục bên dưới. Từ `2.3.0` trở đi, bản phát hành được CI tự build từ tag.

## [2.3.0] - 2026-12-04

### Thêm

- CI GitHub Actions tự build `ukpatch.dll` và đóng gói bản phát hành khi đẩy tag `v*`: file `UniKey-4.6RC2-patch-vX.Y.Z-x64.zip` (kèm `.sha256`) gồm `UniKeyNT.exe` đã vá, `ukpatch.dll`, `keymap.txt`, README, CHANGELOG và hướng dẫn VS Code.
- Smoke test trong CI chạy `UniKeyNT.exe --version` (phải in đúng version của patch) và `--get` (phải báo UniKey chưa chạy).
- `UniKeyNT.exe --version` và `--help` ghi rõ hai dòng: phiên bản bộ patch và bản UniKey gốc (4.6 RC2 build 230919, Phạm Kim Long).
- `CHANGELOG.md` và quy ước đánh version: tag `vX.Y.Z` phải khớp `src/common/version.h`.

## [2.2.0] - 2026-11-28

Commit `a7064b1`.

### Thêm

- Nút `...` trong bảng điều khiển của chính UniKey (phần Mở rộng), ngay bên phải ô "Bật/Tắt theo từng ứng dụng", để mở cửa sổ luật theo ứng dụng; có tooltip.

### Thay đổi

- Ô "Bật/Tắt theo từng ứng dụng" của UniKey được thu hẹp để nhường chỗ cho nút `...` (dùng hook `WH_CBT` trên luồng giao diện của UniKey).
- README được cập nhật theo tính năng mới.

## [2.1.0] - 2026-11-28

Commit `5009a8a`.

### Thêm

- Dấu ngắm (+) cạnh ô chọn ứng dụng: nhấn giữ, kéo tới bất kỳ cửa sổ nào rồi thả để tự điền tên `.exe` của ứng dụng đó; dòng trạng thái hiện tên ứng dụng dưới con trỏ khi đang kéo.

### Sửa lỗi

- Sửa lỗi UniKey bị crash khi mở cửa sổ luật theo ứng dụng (lỗi truy cập bộ nhớ trong `combase.dll` / `urlmon.dll`).
- Khởi tạo COM (STA) trên luồng agent.

### Gỡ bỏ

- Nút "Duyệt..." chọn file `.exe` trong cửa sổ luật theo ứng dụng: hộp thoại mở file của Windows nạp shell extension vào UniKey và gây crash; đã thay bằng dấu ngắm.

## [2.0.0] - 2026-11-28

Commit `48e5452`.

### Thay đổi (không tương thích ngược)

- **Gỡ bỏ `ukctl.exe` và `ukapps.exe`, cùng thư mục `bin/`.** Mọi tính năng nay chạy ngay bên trong UniKey qua `ukpatch.dll` đặt cạnh `UniKeyNT.exe`.
- **Lệnh CLI đổi thành `UniKeyNT.exe --get | --set <vn|en> | --toggle | --status | --apps ...`** (trước đây là `ukctl get | set | toggle | status | apps`). Script và cấu hình VS Code dùng `ukctl.exe` phải đổi sang cú pháp mới.
- `UniKeyNT.exe` sau khi vá phụ thuộc vào `ukpatch.dll`: thiếu file này UniKey sẽ không khởi động được.
- File luật theo ứng dụng đổi từ `ukapps.ini` sang `ukpatch.ini`, nằm cạnh `UniKeyNT.exe`.
- UniKey 4.6 RC2 là bản cuối cùng nên dự án vá thẳng vào tiến trình UniKey thay vì dùng công cụ chạy kèm tách rời.

### Thêm

- CLI tích hợp trong exe: gọi `UniKeyNT.exe --...` không khởi động thêm một UniKey thứ hai (DLL chuyển hướng entry point).
- Luồng agent chạy trong UniKey: nhận lệnh từ CLI và tự áp dụng luật `vn` / `en` / `off` khi đổi cửa sổ.
- Mục "Bật/tắt theo ứng dụng..." trong menu chuột phải của icon khay UniKey, mở cửa sổ luật theo ứng dụng.
- `patches/loader/add_import.py`: chèn import `ukpatch.dll!UkPatchLoad` vào `UniKeyNT.exe` (chạy lặp lại an toàn, có sao lưu).
- `scripts/build.ps1 -Install`: thoát UniKey bằng lệnh Exit của chính UniKey, chép `ukpatch.dll`, vá exe rồi mở lại UniKey.
- `UniKeyNT.exe` và `ukpatch.dll` đã vá được đưa vào repo.

## [1.2.0] - 2026-11-28

Commit `1184301`.

### Thêm

- `ukapps.exe`: tiến trình nền kèm cửa sổ cài đặt tiếng Việt để bật/tắt tiếng Việt theo từng ứng dụng, kiểu EVKey.
- Ba kiểu luật cho mỗi ứng dụng: `vn`, `en` hoặc `off` (loại trừ: luôn giữ tiếng Anh, nếu bật V thì khoảng 150 ms sau tự chuyển lại E).
- Ứng dụng chưa có luật vẫn dùng chế độ theo ứng dụng có sẵn của UniKey 4.6 (PerAppMode); luật của `ukapps` chạy khoảng 80 ms sau khi đổi cửa sổ nên được ưu tiên.
- Tùy chọn tự chạy cùng Windows, cùng các tham số `--background`, `--reload`, `--quit`.
- README tiếng Việt.

### Thay đổi

- Thanh taskbar, Alt+Tab và Start/Search được bỏ qua khi xác định ứng dụng đang dùng.

## [1.1.0] - 2026-11-28

Commits `cea9bf2` và `3dc10f3`.

### Thêm

- `ukctl.exe`: điều khiển V/E từ dòng lệnh (`ukctl get | set <vn|en> | toggle | status`), dùng cho tích hợp trình soạn thảo như `autoSwitchInputMethod` của VSCodeVim.
- Hướng dẫn tích hợp VS Code Vim: `docs/vscode-vim.md`.
- Lệnh `ukctl apps` và file luật `ukapps.ini` dùng chung.
- Build bằng CMake và MinGW qua `scripts/build.ps1`.
- `.gitignore` cho file build, bản sao lưu và trạng thái chạy của UniKey.

### Thay đổi

- Sắp xếp lại repo: `icon-tools/` chuyển thành `patches/icons/`, `patch_unikey_winspace.py` chuyển vào `patches/winspace/`.
- Script `patch_unikey_winspace.py` dùng đường dẫn tương đối theo repo và nhận đường dẫn file đích từ dòng lệnh.

## [1.0.0] - 2026-10-14

Commits `772e594` và `eee7bd8`.

### Thêm

- Bản vá nhị phân `UniKeyNT.exe` để chuyển chế độ V/E bằng phím `Win+Space` (script `patch_unikey_winspace.py`; tự tạo bản sao lưu `.bak`, chạy lặp lại an toàn).
- Nhãn phím tắt trong hộp thoại cấu hình đổi từ "ALT + Z" thành "WIN + SPACE".
- Bộ icon khay V/E kiểu outline (`A-outline-light_V.ico`, `A-outline-light_E.ico`), cùng `make-icons.ps1` để sinh icon và `inject.ps1` để chèn vào exe.
- `UniKeyNT.exe` đã vá và `keymap.txt` (bảng phím Telex tùy chỉnh) được đưa vào repo.

[2.3.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v2.3.0
[2.2.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v2.2.0
[2.1.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v2.1.0
[2.0.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v2.0.0
[1.2.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v1.2.0
[1.1.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v1.1.0
[1.0.0]: https://github.com/CozyCode890/Unikey-Patch/releases/tag/v1.0.0
