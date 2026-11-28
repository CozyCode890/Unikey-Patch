# Tích hợp ukctl với VS Code (VSCodeVim)

Hướng dẫn cấu hình extension **VSCodeVim** tự động chuyển bộ gõ sang tiếng Anh khi rời Insert mode và khôi phục trạng thái bộ gõ khi quay lại Insert mode thông qua `ukctl.exe`.

## Điều kiện trước khi cài đặt

- Đã build và cài đặt `ukctl.exe` vào `bin\` (xem hướng dẫn build trong [README.md](../README.md)).
- `UniKeyNT.exe` đang chạy bình thường.

## Bước 1: Kiểm tra nhanh `ukctl.exe`

Mở terminal tại thư mục gốc repo và chạy thử:

```powershell
bin\ukctl.exe get
bin\ukctl.exe set en
```

Lệnh đầu tiên phải in ra `vn` hoặc `en`, lệnh thứ hai chuyển UniKey sang tiếng Anh với mã thoát `0`.

## Bước 2: Cấu hình `settings.json` của VS Code

Mở `settings.json` trong VS Code và thêm các thiết lập sau (thay `<bạn>` hoặc toàn bộ đường dẫn cho đúng với vị trí thư mục repo trên máy, lưu ý escape dấu `\` thành `\\` trong JSON):

```json
{
  "vim.autoSwitchInputMethod.enable": true,
  "vim.autoSwitchInputMethod.defaultIM": "en",
  "vim.autoSwitchInputMethod.obtainIMCmd": "C:\\Users\\<bạn>\\UniKey\\bin\\ukctl.exe get",
  "vim.autoSwitchInputMethod.switchIMCmd": "C:\\Users\\<bạn>\\UniKey\\bin\\ukctl.exe set {im}"
}
```

### Cơ chế hoạt động

- Khi rời Insert mode (về Normal mode): VSCodeVim gọi `obtainIMCmd` để lưu lại chế độ hiện tại (ví dụ `vn`), sau đó gọi `switchIMCmd` để chuyển sang `en`.
- Khi vào lại Insert mode: VSCodeVim gọi `switchIMCmd` với giá trị đã lưu để khôi phục chế độ gõ trước đó.

## Lưu ý quan trọng

1. **Không đặt luật `ukapps` cho `code.exe`**: khi dùng VSCodeVim để quản lý bộ gõ, không nên cấu hình luật trong `ukapps.exe` cho `code.exe`, vì mỗi lần focus lại cửa sổ VS Code, luật của `ukapps` sẽ ghi đè trạng thái hiện tại của Vim.
2. **Âm thanh khi chuyển chế độ**: nếu UniKey đang bật tùy chọn âm thanh khi chuyển chế độ (`SoundOnSwitch`), mỗi lần nhấn `Esc` về Normal mode có thể phát ra tiếng chuyển. Nên tắt tùy chọn âm thanh này trong UniKey nếu gây phiền.

## Xử lý sự cố

- **`ukctl` báo mã thoát `2` (hoặc không đọc được trạng thái)**:
  - Kiểm tra xem `UniKeyNT.exe` đã chạy chưa và có đúng là bản UniKey 4.6 RC2 x64 được hỗ trợ hay không.
  - Kiểm tra quyền chạy tiến trình: nếu UniKey đang chạy bằng quyền Administrator nhưng VS Code / terminal chạy ở quyền người dùng thường, `ukctl.exe` sẽ không truy cập được bộ nhớ của UniKey. Cần chạy cùng mức quyền.
- **Bộ gõ không tự chuyển khi đổi mode trong VS Code**:
  - Kiểm tra lại đường dẫn tuyệt đối tới `ukctl.exe` trong `settings.json`.
  - Đảm bảo mọi dấu `\` trong chuỗi JSON đều đã được escape thành `\\`.
  - Chạy lại lệnh kiểm tra ở Bước 1 trực tiếp trong terminal tích hợp của VS Code để xác nhận `ukctl.exe` hoạt động trong môi trường đó.

## Dùng với các công cụ khác (Neovim / Vim)

Cách tiếp cận gọi lệnh ngoài này cũng áp dụng được cho các trình soạn thảo khác như Neovim hoặc Vim thông qua `autocmd` cho sự kiện `InsertLeave` và `InsertEnter` gọi `ukctl`.

Ví dụ ngắn với Neovim bằng Lua (tự chuyển về tiếng Anh khi rời Insert mode):

```lua
vim.api.nvim_create_autocmd("InsertLeave", {
  callback = function()
    vim.fn.system({ "C:\\Users\\<bạn>\\UniKey\\bin\\ukctl.exe", "set", "en" })
  end,
})
```
