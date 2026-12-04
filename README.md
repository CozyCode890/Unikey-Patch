# Unikey-Patch

Bản vá nhị phân và DLL mở rộng cho **UniKey 4.6 RC2 x64** (build 230919 — bản cuối, không có bản mới). Không còn công cụ chạy kèm tách rời: mọi tính năng được vá thẳng vào tiến trình UniKey thông qua `ukpatch.dll` đặt cạnh `UniKeyNT.exe`.

## Mục lục

- [Tính năng](#tính-năng)
- [Cách hoạt động](#cách-hoạt-động)
- [Cấu trúc thư mục](#cấu-trúc-thư-mục)
- [Cài đặt & build](#cài-đặt--build)
- [CLI điều khiển](#cli-điều-khiển)
- [Bật/tắt theo ứng dụng](#bậttắt-theo-ứng-dụng)
- [Dùng với VS Code Vim](#dùng-với-vs-code-vim)
- [Vá nhị phân UniKey (Win+Space, icon, loader)](#vá-nhị-phân-unikey-winspace-icon-loader)
- [Phiên bản & phát hành](#phiên-bản--phát-hành)
- [Giới hạn đã biết](#giới-hạn-đã-biết)
- [Ghi chú phát triển](#ghi-chú-phát-triển)
- [Giấy phép & ghi công](#giấy-phép--ghi-công)

## Tính năng

- **Vá nhị phân `UniKeyNT.exe`**:
  - Đổi phím tắt chuyển chế độ V/E từ `Alt+Z` sang `Win+Space` và thay bộ icon khay V/E kiểu outline.
  - Chèn thêm một import (`ukpatch.dll!UkPatchLoad`) để Windows tự động nạp `ukpatch.dll` đặt cạnh `UniKeyNT.exe`. Nếu thiếu `ukpatch.dll`, UniKey sẽ không khởi động được.
- **CLI tích hợp trong `UniKeyNT.exe`**: đọc, đặt, chuyển đổi trạng thái V/E và quản lý luật theo ứng dụng trực tiếp qua `UniKeyNT.exe`, thời gian thực thi khoảng ~30 ms mỗi lần gọi (đo thực tế: 10 lần `--get` ≈ 0,32 s).
- **Bật/tắt theo ứng dụng (kiểu EVKey)**: tự động chuyển V/E hoặc loại trừ (giữ tiếng Anh) theo tiến trình đang focus, mở giao diện cài đặt từ menu chuột phải của icon UniKey dưới khay hệ thống, nút **`...`** trong bảng điều khiển UniKey hoặc qua CLI.

## Cách hoạt động

Khi `UniKeyNT.exe` khởi động bình thường, Windows nạp `ukpatch.dll` vào ngay bên trong tiến trình UniKey và DLL này mở một luồng **agent** để thực hiện:

1. **Cửa sổ ẩn nhận lệnh**: tiếp nhận và xử lý các yêu cầu từ CLI.
2. **Theo dõi ứng dụng đang focus**: áp dụng luật bật/tắt theo ứng dụng khi người dùng chuyển cửa sổ.
3. **Hook `TrackPopupMenu`**: chèn mục **"Bật/tắt theo ứng dụng..."** (hoặc **"Per-app V/E rules..."** khi dùng giao diện tiếng Anh) vào menu chuột phải của icon UniKey dưới khay hệ thống, nằm ngay phía trên mục **Configuration / Bảng điều khiển**.
4. **Hook `WH_CBT` trên luồng giao diện**: khi hộp thoại cấu hình (resource `129`) của UniKey được kích hoạt, thu hẹp ô **"Bật/Tắt theo từng ứng dụng"** (id `1041`), chèn nút **`...`** ngay bên phải (tooltip `"Bật/tắt theo ứng dụng..."`) và subclass hộp thoại để bắt sự kiện click.

Chi tiết tương tác nội bộ:

- **Đọc trạng thái V/E**: đọc trực tiếp trong bộ nhớ của tiến trình UniKey (tìm vị trí bằng mẫu lệnh máy và kiểm chứng bằng handle cửa sổ).
- **Chuyển chế độ V/E**: gửi đúng thông điệp click chuột trái lên icon khay của UniKey, nhờ đó UniKey tự xử lý cập nhật icon và phát âm thanh (nếu có).
- **Chế độ dòng lệnh**: khi gọi `UniKeyNT.exe --...`, `ukpatch.dll` chuyển hướng entry point của file thực thi sang trình xử lý CLI nên UniKey không khởi động thêm lần hai.

## Cấu trúc thư mục

```text
Unikey-Patch/
├── UniKeyNT.exe                         # UniKey 4.6 RC2 x64 đã vá
├── ukpatch.dll                          # DLL tính năng (được commit cùng exe)
├── keymap.txt                           # Bảng phím Telex của UniKey
├── CMakeLists.txt                       # Cấu hình build CMake
├── patches/
│   ├── winspace/
│   │   └── patch_unikey_winspace.py     # Vá Win+Space thay Alt+Z và chèn icon
│   ├── icons/
│   │   ├── make-icons.ps1               # Sinh bộ icon V/E kiểu outline
│   │   ├── inject.ps1                   # Chèn icon vào file exe
│   │   └── *.ico                        # 2 file icon V/E
│   └── loader/
│       └── add_import.py                # Chèn import ukpatch.dll!UkPatchLoad vào exe
├── src/
│   ├── common/                          # appconfig (luật theo ứng dụng, ukpatch.ini), version.h
│   └── ukpatch/
│       ├── dllmain.cpp                  # Nạp DLL và chuyển hướng chế độ dòng lệnh
│       ├── cli.cpp                      # Xử lý các lệnh CLI
│       ├── agent.cpp                    # Luật theo ứng dụng, mục menu khay và cửa sổ cài đặt
│       ├── unikey.cpp                   # Đọc/chuyển trạng thái V/E trong tiến trình UniKey
│       └── ukpatch.rc                   # Tài nguyên hộp thoại
├── .github/workflows/release.yml       # CI: build + phát hành khi đẩy tag vX.Y.Z
├── CHANGELOG.md                         # Lịch sử thay đổi theo phiên bản của patch
├── scripts/
│   ├── release-notes.ps1                # Trích release notes từ CHANGELOG.md
│   └── build.ps1                        # Script build bằng CMake + Ninja + MinGW GCC
├── docs/
│   └── vscode-vim.md                    # Hướng dẫn dùng với VSCodeVim / Neovim
└── build/                               # Thư mục trung gian khi build (bị .gitignore)
```

Ngoài `build/`, file cấu hình `ukpatch.ini` và các file sao lưu `*.bak` cũng nằm trong `.gitignore`.

## Cài đặt & build

Cài đặt toolchain (chỉ cần thực hiện một lần):

```powershell
scoop install mingw cmake ninja
```

Build và cài đặt:

```powershell
# Build ra build\ukpatch.dll
pwsh scripts/build.ps1

# Cài đặt: thoát UniKey đang chạy, chép ukpatch.dll vào gốc repo,
# chạy add_import.py lên UniKeyNT.exe rồi mở lại UniKey
pwsh scripts/build.ps1 -Install

# Tùy chọn bổ sung: build sạch hoặc cấu hình Debug
pwsh scripts/build.ps1 -Clean -Config Debug -Install
```

- Khi chạy với `-Install`, script thoát UniKey đang chạy bằng lệnh Exit của chính UniKey (không kill tiến trình; nếu UniKey không thoát trong 5 giây thì báo lỗi), chép `ukpatch.dll` ra thư mục gốc repo, chạy `add_import.py` lên `UniKeyNT.exe`, rồi mở lại UniKey.
- `ukpatch.dll` được build tĩnh, chỉ phụ thuộc vào các DLL hệ thống của Windows.

## CLI điều khiển

Mọi thao tác dòng lệnh được thực hiện bằng cách gọi trực tiếp `UniKeyNT.exe`:

| Lệnh | Mô tả |
| --- | --- |
| `UniKeyNT.exe --get` | In trạng thái hiện tại: `vn` hoặc `en` |
| `UniKeyNT.exe --set <vn\|en>` | Đặt chế độ V/E (bí danh hỗ trợ: `v`, `e`, `on`, `off`, `1`, `0`) |
| `UniKeyNT.exe --toggle` | Chuyển đổi qua lại V ↔ E và in ra chế độ mới |
| `UniKeyNT.exe --status` | Hiển thị PID, file cấu hình và chế độ hiện tại |
| `UniKeyNT.exe --apps list` | Liệt kê các luật ứng dụng đang cấu hình |
| `UniKeyNT.exe --apps add <exe> <vn\|en\|off>` | Thêm hoặc cập nhật luật cho `<exe>` |
| `UniKeyNT.exe --apps remove <exe>` | Xóa luật của `<exe>` |
| `UniKeyNT.exe --apps ui` | Mở cửa sổ cài đặt luật theo ứng dụng |
| `UniKeyNT.exe --help` | Hiển thị hướng dẫn sử dụng |
| `UniKeyNT.exe --version` | Hiển thị thông tin phiên bản |

**Mã thoát:**

- `0`: thành công.
- `1`: sai cú pháp lệnh.
- `2`: UniKey chưa chạy.
- `3`: thao tác thất bại.

**Lưu ý khi dùng trong PowerShell:**

Vì `UniKeyNT.exe` là ứng dụng GUI nên PowerShell không chờ tiến trình kết thúc và không bắt được stdout khi viết `$x = & UniKeyNT.exe --get`. Hãy dùng pipe để PowerShell chờ và đọc kết quả:

```powershell
.\UniKeyNT.exe --get | Out-String
# hoặc
.\UniKeyNT.exe --get | Write-Output
```

Khi gõ tay trực tiếp trong terminal, kết quả vẫn được in ra (có thể xuất hiện sau dấu nhắc). Các môi trường như Node/VS Code, `cmd /c` và các script dùng pipe đều đọc stdout bình thường.

## Bật/tắt theo ứng dụng

Mở cửa sổ cấu hình theo một trong ba cách: chọn mục **"Bật/tắt theo ứng dụng..."** (giao diện tiếng Anh: **"Per-app V/E rules..."**) trong menu chuột phải của icon UniKey dưới khay; bấm nút **`...`** ngay bên phải ô **"Bật/Tắt theo từng ứng dụng"** trong phần **Mở rộng → Hệ thống** của bảng điều khiển UniKey; hoặc chạy `UniKeyNT.exe --apps ui`.

### Giao diện cài đặt

Cửa sổ **"UniKey – Bật/tắt theo ứng dụng"** gồm:

- Ô chọn ứng dụng: chọn từ danh sách ứng dụng đang mở, gõ trực tiếp tên `.exe`, hoặc **nhấn giữ dấu ngắm (+) bên phải ô, kéo tới cửa sổ cần chọn rồi thả** — tên file `.exe` của cửa sổ đó được điền tự động (trong lúc kéo, dòng trạng thái hiện tên ứng dụng dưới con trỏ).
- Không có nút chọn file `.exe` từ ổ đĩa: hộp thoại mở file của Windows nạp shell extension vào tiến trình UniKey và từng làm UniKey crash, nên đã bị bỏ.
- Chọn chế độ và nút **"Thêm / Cập nhật"**.
- Danh sách luật (nhấn phím `Delete` hoặc nút **"Xóa"** để xóa).
- Dòng hiển thị trạng thái UniKey.
- Nút **"Đóng"**.

### Cơ chế áp dụng luật

- **3 chế độ luật:**
  - `vn`: chuyển sang tiếng Việt khi ứng dụng được focus.
  - `en`: chuyển sang tiếng Anh khi ứng dụng được focus.
  - `off`: loại trừ — luôn giữ tiếng Anh; nếu bật tiếng Việt thủ công, khoảng ~150 ms sau sẽ tự chuyển về tiếng Anh.
- **Chuyển đổi giữa các cửa sổ:** luật chỉ áp dụng khi đổi sang ứng dụng khác; chuyển qua lại giữa các cửa sổ của cùng một ứng dụng vẫn giữ nguyên lựa chọn thủ công. Thanh taskbar, `Alt+Tab` và Start/Search được bỏ qua.
- **Ứng dụng không có luật:** nhường cho tính năng `PerAppMode` có sẵn của UniKey 4.6 (`HKCU\Software\PkLong\UniKey`, `PerAppMode=1`, lưu trạng thái ở `uk_process_state.txt`) tự nhớ. Luật của `ukpatch.dll` áp dụng trễ khoảng ~80 ms để thắng thao tác khôi phục của UniKey.

### File cấu hình

Luật được lưu tại `ukpatch.ini` đặt cạnh `UniKeyNT.exe`:

```ini
[Apps]
windowsterminal.exe=en
```

Khi sửa tay file `ukpatch.ini`, có thể chạy `UniKeyNT.exe --apps list` để xem lại cấu hình. Luật mới được áp dụng ngay khi chỉnh bằng `UniKeyNT.exe --apps add/remove` hoặc qua cửa sổ cài đặt; nếu sửa tay trực tiếp file `ukpatch.ini`, cần khởi động lại UniKey để áp dụng.

## Dùng với VS Code Vim

`UniKeyNT.exe` hỗ trợ VSCodeVim tự chuyển về tiếng Anh (`en`) khi thoát Insert mode và khôi phục lại bộ gõ trước đó khi vào lại Insert mode. Lưu ý không đặt luật theo ứng dụng cho `code.exe` khi sử dụng cách này để tránh xung đột. Xem hướng dẫn cấu hình chi tiết tại [docs/vscode-vim.md](docs/vscode-vim.md).

## Vá nhị phân UniKey (Win+Space, icon, loader)

Repo đã kèm sẵn `UniKeyNT.exe` đã vá cùng `ukpatch.dll` ở thư mục gốc. Nếu cần tự vá lại trên bản `UniKeyNT.exe` gốc (cần **thoát UniKey trước khi vá**), phải thực hiện đúng theo thứ tự hai bước sau:

1. **Vá `Win+Space` thay `Alt+Z` và chèn icon V/E** (dùng bộ tài nguyên trong `patches/icons/`):

```powershell
python patches/winspace/patch_unikey_winspace.py [đường_dẫn\UniKeyNT.exe ...]
```

2. **Chèn import `ukpatch.dll!UkPatchLoad`**:

```powershell
# Chèn import (thêm section .ukimp, tạo backup UniKeyNT.exe.pre-loader.bak)
python patches/loader/add_import.py UniKeyNT.exe

# Kiểm tra trạng thái import đã được chèn hay chưa
python patches/loader/add_import.py --check UniKeyNT.exe
```

- **Thứ tự bắt buộc**: phải chạy bước (1) trước bước (2), vì `patch_unikey_winspace.py` ghi lại `.rsrc` bằng `UpdateResource`.
- Script `add_import.py` hoạt động theo kiểu idempotent (chạy lại không gây lỗi), tự tạo bản sao lưu `UniKeyNT.exe.pre-loader.bak`, và xóa mục chữ ký số cũ đã mất hiệu lực.

## Phiên bản & phát hành

- Số phiên bản `vX.Y.Z` là phiên bản của **bộ patch** (Unikey-Patch). UniKey bên trong luôn là **UniKey 4.6 RC2 (build 230919) của Phạm Kim Long**; `UniKeyNT.exe --version` in cả hai dòng.
- Lịch sử thay đổi theo từng phiên bản: [CHANGELOG.md](CHANGELOG.md). Mỗi phiên bản có một tag `vX.Y.Z` trỏ tới commit tương ứng.
- Phát hành: tăng `UKPATCH_VERSION` trong `src/common/version.h`, ghi mục mới trong `CHANGELOG.md`, commit, rồi đẩy tag:

```powershell
git tag -a v2.3.0 -m "Unikey-Patch 2.3.0"
git push origin v2.3.0
```

- Workflow `.github/workflows/release.yml` (GitHub Actions, Windows + MSYS2 UCRT64) sẽ: kiểm tra tag khớp `version.h`, build `ukpatch.dll`, kiểm tra `UniKeyNT.exe` có import `ukpatch.dll`, chạy thử `UniKeyNT.exe --version` / `--get`, rồi tạo GitHub Release kèm `UniKey-4.6RC2-patch-vX.Y.Z-x64.zip` và file `.sha256`. Nội dung release lấy từ mục tương ứng trong `CHANGELOG.md` (`scripts/release-notes.ps1`).
- Phát hành lại một tag đã có: chạy workflow **Release** thủ công (workflow_dispatch) với tham số `tag`.
- Chạy thử không phát hành: chạy workflow **Release** thủ công, bỏ chọn `publish`; workflow vẫn build và smoke test, file zip được giữ ở mục Artifacts của lần chạy:

```powershell
gh workflow run release.yml -f tag=v2.3.0 -f publish=false
```

## Giới hạn đã biết

- **Chỉ hỗ trợ UniKey x64 4.6 RC2** (build 230919): không hoạt động với bản x86 hoặc phiên bản khác.
- **`ukpatch.dll` phải nằm cạnh `UniKeyNT.exe`**: thiếu `ukpatch.dll` thì UniKey không khởi động được.
- **Chữ ký số gốc không còn**: vì `UniKeyNT.exe` đã bị sửa đổi, mục chữ ký số gốc của UniKey đã mất hiệu lực và bị xóa.
- **Khác mức quyền admin (UIPI)**: nếu `UniKeyNT.exe` đang chạy với quyền Administrator còn tiến trình gọi CLI chạy ở quyền người dùng thường, CLI sẽ không gửi lệnh được cho UniKey.

## Ghi chú phát triển

Dự án được phát triển qua hai vòng theo mô hình phối hợp 2 agent:

- Vòng 1 xây dựng công cụ chạy kèm (`ukctl`/`ukapps`) đọc bộ nhớ UniKey từ tiến trình ngoài; vòng 2 chuyển sang vá thẳng vào `UniKeyNT.exe` theo yêu cầu vì UniKey 4.6 là bản cuối cùng.
- **Claude Code (agent chính)**: dịch ngược UniKey 4.6, viết `ukpatch.dll` và kiểm thử trực tiếp với UniKey thật.
- **Antigravity CLI (`agy`, agent phụ)**: tóm tắt tính năng EVKey, viết `scripts/build.ps1` (bao gồm cả luồng `-Install` mới), `.gitignore`, `patches/loader/add_import.py` (agent chính bổ sung phần xóa mục chữ ký số cũ), và biên soạn bộ tài liệu tiếng Việt.

Mọi thay đổi của agent phụ đều được agent chính rà soát và kiểm thử.

## Giấy phép & ghi công

- **UniKey** © Phạm Kim Long. Mã nguồn UniKey GPL cũ ([hochanh/unikey-source](https://github.com/hochanh/unikey-source)) được dùng để tham khảo cấu trúc nội bộ.
- **EVKey** © Lâm Quang Minh ([lamquangminh/EVKey](https://github.com/lamquangminh/EVKey)) là nguồn tham khảo cho ý tưởng bật/tắt theo ứng dụng.
- Repository này chỉ chứa các bản vá và công cụ đi kèm cho UniKey 4.6 RC2 x64.
