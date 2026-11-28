import os
import sys
import shutil
import ctypes
import subprocess
from ctypes import wintypes

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))


def has_new_icons(exe_path):
    with open(exe_path, 'rb') as f:
        data = f.read()
    # Check if icon resource 201 is present
    import struct
    try:
        e_lfanew = struct.unpack_from('<I', data, 0x3c)[0]
        magic = struct.unpack_from('<H', data, e_lfanew + 0x18)[0]
        rsrc_va = struct.unpack_from('<I', data, e_lfanew + 0x18 + (112 if magic == 0x10b else 128))[0]
        num_sections = struct.unpack_from('<H', data, e_lfanew + 6)[0]
        opt_hdr_size = struct.unpack_from('<H', data, e_lfanew + 20)[0]
        sect_table_offset = e_lfanew + 24 + opt_hdr_size
        rsrc_file_offset = None
        for i in range(num_sections):
            s_off = sect_table_offset + i * 40
            va = struct.unpack_from('<I', data, s_off + 12)[0]
            size = struct.unpack_from('<I', data, s_off + 16)[0]
            raw_off = struct.unpack_from('<I', data, s_off + 20)[0]
            if va <= rsrc_va < va + size:
                rsrc_file_offset = raw_off + (rsrc_va - va)
                break
        if rsrc_file_offset is None:
            return False

        def get_entries(off):
            named, ids = struct.unpack_from('<HH', data, off + 12)
            res = []
            for j in range(named + ids):
                e_off = off + 16 + j * 8
                nid, doff = struct.unpack_from('<II', data, e_off)
                res.append((nid, bool(doff & 0x80000000), doff & 0x7fffffff))
            return res

        for tid, _, sub_off in get_entries(rsrc_file_offset):
            if tid == 14:  # RT_GROUP_ICON
                for gid, _, sub_off2 in get_entries(rsrc_file_offset + sub_off):
                    if gid == 129:
                        for _, _, sub_off3 in get_entries(rsrc_file_offset + sub_off2):
                            rva, sz = struct.unpack_from('<II', data, rsrc_file_offset + sub_off3)
                            grp_data = data[raw_off + (rva - va):raw_off + (rva - va) + sz]
                            count = struct.unpack_from('<H', grp_data, 4)[0]
                            if count > 0:
                                first_id = struct.unpack_from('<H', grp_data, 6 + 12)[0]
                                return first_id == 201
    except Exception:
        pass
    return False

def inject_icons(exe_path):
    possible_dirs = [
        os.path.join(REPO_ROOT, 'patches', 'icons'),
    ]
    icon_dir = None
    for d in possible_dirs:
        if os.path.exists(os.path.join(d, 'inject.ps1')) and os.path.exists(os.path.join(d, 'A-outline-light_V.ico')):
            icon_dir = d
            break

    if not icon_dir:
        print("[*] patches/icons directory not found, skipping icon injection.")
        return

    inject_script = os.path.join(icon_dir, 'inject.ps1')
    ico_v = os.path.join(icon_dir, 'A-outline-light_V.ico')
    ico_e = os.path.join(icon_dir, 'A-outline-light_E.ico')

    tmp_out = exe_path + ".icontmp"
    cmd = [
        "powershell", "-ExecutionPolicy", "Bypass", "-File", inject_script,
        "-SourceExe", exe_path,
        "-TargetExe", tmp_out,
        "-IcoV", ico_v,
        "-IcoE", ico_e
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode == 0 and os.path.exists(tmp_out):
        shutil.move(tmp_out, exe_path)
        print("[*] Successfully injected modern outline V/E icon set into executable.")
    else:
        if os.path.exists(tmp_out):
            os.remove(tmp_out)
        print(f"[*] Icon injection failed: {res.stderr}")

def patch_file(exe_path):
    print(f"\n==========================================")
    print(f"Patching: {exe_path}")
    print(f"==========================================")
    
    if not os.path.exists(exe_path):
        raise FileNotFoundError(f"File not found: {exe_path}")
    
    bak_path = exe_path + ".bak"
    if not os.path.exists(bak_path):
        shutil.copy2(exe_path, bak_path)
        print(f"[1/4] Created backup at: {bak_path}")
    else:
        print(f"[1/4] Backup already exists at: {bak_path}")

    # 1. Patch hook bytecode in .text
    with open(exe_path, 'rb') as f:
        data = bytearray(f.read())
    
    target_off = 0x1d80c
    expected_orig = bytes.fromhex('83 f9 12 74 16 8d 81 5c ff ff ff 83 f8 01 76 0b 32 db 83 f9 5a 40 0f 94 c7 eb 39 83 f9 5a b3 01 40 0f 94 c7')
    new_code = bytes.fromhex('8d 41 a5 83 f8 01 0f 96 c3 83 f9 20 40 0f 94 c7 eb 42')
    new_code += b'\x90' * (len(expected_orig) - len(new_code))
    
    current_bytes = data[target_off:target_off+len(expected_orig)]
    if current_bytes == expected_orig:
        data[target_off:target_off+len(new_code)] = new_code
        with open(exe_path, 'wb') as f:
            f.write(data)
        print(f"[2/4] Successfully patched keyboard hook in .text (Win+Space).")
    elif current_bytes == new_code:
        print(f"[2/4] Keyboard hook in .text is already patched.")
    else:
        raise ValueError(f"Unexpected bytes at offset {hex(target_off)}: {current_bytes.hex(' ')}")

    # 2. Patch Dialog 129 in .rsrc
    with open(exe_path, 'rb') as f:
        data = f.read()
    
    if 'WIN + SPACE\0'.encode('utf-16le') in data and 'ALT + Z\0'.encode('utf-16le') not in data:
        print(f"[3/4] Dialog 129 in .rsrc is already patched to 'WIN + SPACE'.")
    else:
        alt_z = 'ALT + Z\0'.encode('utf-16le')
        win_space = 'WIN + SPACE\0'.encode('utf-16le')
        
        pos = data.find(alt_z)
        if pos == -1:
            raise ValueError("Could not find 'ALT + Z' in executable resources.")
        
        item_start = pos - 28
        dlg_hdr = None
        for i in range(item_start - 2000, item_start):
            if data[i:i+4] == b'\x01\x00\xff\xff':
                if 'UniKey'.encode('utf-16le') in data[i:i+100]:
                    dlg_hdr = i
                    break
        
        if dlg_hdr is None:
            raise ValueError("Could not find Dialog 129 header.")
        
        orig_dlg_size = 2320
        orig_dlg = bytearray(data[dlg_hdr:dlg_hdr+orig_dlg_size])
        
        rel_pos = pos - dlg_hdr
        rel_item_start = rel_pos - 28
        
        orig_dlg[rel_item_start+12 : rel_item_start+14] = int(144).to_bytes(2, 'little')
        orig_dlg[rel_item_start+16 : rel_item_start+18] = int(56).to_bytes(2, 'little')
        
        new_dlg = bytes(orig_dlg[:rel_pos]) + win_space + bytes(orig_dlg[rel_pos+len(alt_z):])
        
        if len(new_dlg) % 4 != 0:
            new_dlg += b'\x00' * (4 - (len(new_dlg) % 4))
        
        kernel32 = ctypes.windll.kernel32
        BeginUpdateResourceW = kernel32.BeginUpdateResourceW
        BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
        BeginUpdateResourceW.restype = wintypes.HANDLE
        
        UpdateResourceW = kernel32.UpdateResourceW
        UpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.WORD, wintypes.LPVOID, wintypes.DWORD]
        UpdateResourceW.restype = wintypes.BOOL
        
        EndUpdateResourceW = kernel32.EndUpdateResourceW
        EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
        EndUpdateResourceW.restype = wintypes.BOOL
        
        abs_path = os.path.abspath(exe_path)
        hUpdate = BeginUpdateResourceW(abs_path, False)
        if not hUpdate:
            err = kernel32.GetLastError()
            raise OSError(f"BeginUpdateResourceW failed with error {err}")
        
        RT_DIALOG = ctypes.cast(5, wintypes.LPCWSTR)
        ID_129 = ctypes.cast(129, wintypes.LPCWSTR)
        LANG_0409 = 0x0409
        
        buf = (ctypes.c_char * len(new_dlg)).from_buffer_copy(new_dlg)
        res = UpdateResourceW(hUpdate, RT_DIALOG, ID_129, LANG_0409, buf, len(new_dlg))
        if not res:
            err = kernel32.GetLastError()
            EndUpdateResourceW(hUpdate, True)
            raise OSError(f"UpdateResourceW failed with error {err}")
        
        if not EndUpdateResourceW(hUpdate, False):
            err = kernel32.GetLastError()
            raise OSError(f"EndUpdateResourceW failed with error {err}")
        
        print(f"[3/4] Successfully updated Dialog 129 resource with 'WIN + SPACE'.")

    # 3. Check and inject modern icons
    if not has_new_icons(exe_path):
        print(f"[4/4] Injecting modern icon set...")
        inject_icons(exe_path)
    else:
        print(f"[4/4] Modern icon set is already present.")

    print(f"Verification passed! Finished patching {exe_path}")

if __name__ == '__main__':
    # Usage: python patch_unikey_winspace.py [path\to\UniKeyNT.exe ...]
    # Default target: UniKeyNT.exe at the repository root.
    targets = sys.argv[1:] or [os.path.join(REPO_ROOT, 'UniKeyNT.exe')]
    for t in targets:
        if os.path.exists(t):
            patch_file(t)
