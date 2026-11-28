# Tích hợp UniKeyNT.exe với VS Code (VSCodeVim)

Hướng dẫn cấu hình extension **VSCodeVim** tự động chuyển bộ gõ sang tiếng Anh khi rời Insert mode và khôi phục trạng thái bộ gõ khi quay lại Insert mode thông qua CLI tích hợp ngay trong `UniKeyNT.exe`.

## Mục lục

- [Điều kiện trước khi cài đặt](#điều-kiện-trước-khi-cài-đặt)
- [Bước 1: Kiểm tra nhanh trong terminal](#bước-1-kiểm-tra-nhanh-trong-terminal)
- [Bước 2: Cấu hình settings.json của VS Code](#bước-2-cấu-hình-settingsjson-của-vs-code)
- [Lưu ý quan trọng](#lưu-ý-quan-trọng)
- [Xử lý sự cố](#xử-lý-sự-cố)
- [Dùng với các công cụ khác (Neovim / Vim)](#dùng-với-các-công-cụ-khác-neovim--vim)

## Điều kiện trước khi cài đặt

- Có `UniKeyNT.exe` đã vá đặt cạnh `ukpatch.dll` (xem hướng dẫn build và cài đặt trong [README.md](../README.md)).
- `UniKeyNT.exe` đang chạy bình thường.

## Bước 1: Kiểm tra nhanh trong terminal

Mở terminal tại thư mục gốc repo và chạy thử:

```powershell
.\UniKeyNT.exe --get | Out-String
.\UniKeyNT.exe --set en
```

Lệnh đầu tiên phải in ra `vn` hoặc `en`, lệnh thứ hai chuyển UniKey sang tiếng Anh với mã thoát `0`.

> Lưu ý PowerShell: vì `UniKeyNT.exe` là ứng dụng GUI nên PowerShell không chờ và không bắt được stdout nếu không dùng pipe (như `| Out-String`). Node/VS Code, `cmd /c` và các script dùng pipe đều đọc được kết quả bình thường.

## Bước 2: Cấu hình settings.json của VS Code

Mở `settings.json` trong VS Code và thêm các thiết lập sau (thay `<bạn>` hoặc toàn bộ đường dẫn cho đúng với vị trí thư mục repo trên máy, lưu ý escape dấu `\` thành `\\` trong JSON):

```json
{
  "vim.autoSwitchInputMethod.enable": true,
  "vim.autoSwitchInputMethod.defaultIM": "en",
  "vim.autoSwitchInputMethod.obtainIMCmd": "C:\\Users\\<bạn>\\UniKey\\UniKeyNT.exe --get",
  "vim.autoSwitchInputMethod.switchIMCmd": "C:\\Users\\<bạn>\\UniKey\\UniKeyNT.exe --set {im}"
}
```

### Cơ chế hoạt động

- Khi rời Insert mode (về Normal mode): VSCodeVim gọi `obtainIMCmd` để lưu lại chế độ hiện tại (ví dụ `vn`), sau đó gọi `switchIMCmd` để chuyển sang `en`.
- Khi vào lại Insert mode: VSCodeVim gọi `switchIMCmd` với giá trị đã lưu để khôi phục chế độ gõ trước đó.

## Lưu ý quan trọng

1. **Không đặt luật theo ứng dụng cho `code.exe`**: khi dùng VSCodeVim để quản lý bộ gõ, không nên cấu hình luật bật/tắt theo ứng dụng cho `code.exe`, vì mỗi lần focus lại cửa sổ VS Code, luật ứng dụng sẽ ghi đè trạng thái hiện tại của Vim.
2. **Âm thanh khi chuyển chế độ**: nếu UniKey đang bật tùy chọn âm thanh khi chuyển chế độ (`SoundOnSwitch`), mỗi lần nhấn `Esc` về Normal mode có thể phát ra tiếng chuyển. Nên tắt tùy chọn âm thanh này trong UniKey nếu gây phiền.
3. **Escape dấu `\` trong JSON**: mọi dấu `\` trong đường dẫn ở `settings.json` phải được viết thành `\\`.
4. **Cùng mức quyền admin**: nếu `UniKeyNT.exe` đang chạy bằng quyền Administrator trong khi VS Code chạy ở quyền người dùng thường, CLI sẽ không gửi lệnh điều khiển được cho UniKey.

## Xử lý sự cố

- **`UniKeyNT.exe` báo mã thoát `2`**:
  - Cho biết UniKey chưa chạy hoặc đang chạy bản UniKey chưa được vá (thiếu `ukpatch.dll` đặt cạnh `UniKeyNT.exe`).
  - Kiểm tra lại xem đúng bản `UniKeyNT.exe` 4.6 RC2 x64 đã vá kèm `ukpatch.dll` đã được khởi động hay chưa.
- **Không điều khiển được dù UniKey đang chạy**:
  - Kiểm tra mức quyền chạy tiến trình: nếu UniKey đang chạy bằng quyền Administrator nhưng VS Code / terminal chạy ở quyền người dùng thường, cần chạy cùng mức quyền để không bị chặn.
- **Bộ gõ không tự chuyển khi đổi mode trong VS Code**:
  - Kiểm tra lại đường dẫn tuyệt đối tới `UniKeyNT.exe` trong `settings.json`.
  - Đảm bảo mọi dấu `\` trong chuỗi JSON đều đã được escape thành `\\`.
  - Chạy lại lệnh kiểm tra ở Bước 1 (`UniKeyNT.exe --get | Out-String`) trực tiếp trong terminal tích hợp của VS Code để xác nhận CLI hoạt động trong môi trường đó.

## Dùng với các công cụ khác (Neovim / Vim)

Cách tiếp cận gọi lệnh ngoài này cũng áp dụng được cho các trình soạn thảo khác như Neovim hoặc Vim thông qua `autocmd` cho sự kiện `InsertLeave` và `InsertEnter` gọi `UniKeyNT.exe`.

Ví dụ ngắn với Neovim bằng Lua (tự chuyển về tiếng Anh khi rời Insert mode):

```lua
vim.api.nvim_create_autocmd("InsertLeave", {
  callback = function()
    vim.fn.system({ "C:\\Users\\<bạn>\\UniKey\\UniKeyNT.exe", "--set", "en" })
  end,
})
```
