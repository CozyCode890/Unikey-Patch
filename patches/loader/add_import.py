#!/usr/bin/env python3
"""Inject a DLL import descriptor into a PE32+ (x64) executable.

Usage:
    python add_import.py <exe> [--dll ukpatch.dll] [--export UkPatchLoad] [--out <path>] [--check]

Examples:
    python add_import.py UniKeyNT.exe
    python add_import.py UniKeyNT.exe --check
    python add_import.py UniKeyNT.exe --out UniKeyNT.patched.exe

Patching order & deployment notes:
    1. Run this tool AFTER patch_unikey_winspace.py. That patch calls
       UpdateResource, which rewrites the .rsrc section; running import
       injection beforehand would have its appended section overwritten or
       invalidated.
    2. Ensure ukpatch.dll (or the specified DLL) sits alongside UniKeyNT.exe.
       Windows resolves static imports at process startup, so UniKeyNT.exe
       will fail to launch if the injected DLL cannot be found.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import os
import shutil
import struct
import sys

IMAGE_DOS_SIGNATURE = 0x5A4D  # "MZ"
IMAGE_NT_SIGNATURE = 0x00004550  # "PE\0\0"
IMAGE_FILE_MACHINE_AMD64 = 0x8664
IMAGE_NT_OPTIONAL_HDR64_MAGIC = 0x020B

IMAGE_SCN_CNT_INITIALIZED_DATA = 0x00000040
IMAGE_SCN_MEM_READ = 0x40000000
IMAGE_SCN_MEM_WRITE = 0x80000000
UKIMP_CHARACTERISTICS = (
    IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE
)  # 0xC0000040

DIR_IMPORT = 1
DIR_SECURITY = 4
DIR_BOUND_IMPORT = 11
# DataDirectory[12] (IAT) must remain untouched.

OPT_DATA_DIR_OFFSET = 112
SECTION_HDR_SIZE = 40
IMPORT_DESC_SIZE = 20
NEW_SECTION_NAME = b".ukimp\x00\x00"


class PeError(Exception):
    """Raised when the input file is not a supported or valid PE32+ image."""


@dataclass
class SectionHeader:
    index: int
    name: bytes
    virtual_size: int
    virtual_address: int
    size_of_raw_data: int
    pointer_to_raw_data: int
    characteristics: int


@dataclass
class PeInfo:
    e_lfanew: int
    file_hdr_offset: int
    num_sections: int
    size_of_opt_header: int
    opt_hdr_offset: int
    size_of_initialized_data: int
    section_alignment: int
    file_alignment: int
    size_of_image: int
    size_of_headers: int
    num_rva_and_sizes: int
    section_table_offset: int
    sections: list[SectionHeader]


def align_up(value: int, alignment: int) -> int:
    """Round value up to the nearest multiple of alignment."""
    if alignment <= 0:
        raise PeError(f"Invalid alignment value: {alignment}")
    return ((value + alignment - 1) // alignment) * alignment


def parse_pe32_plus(data: bytes) -> PeInfo:
    """Parse and validate PE32+ (x64) headers and section table."""
    if len(data) < 0x40:
        raise PeError("File too small to be a valid PE executable.")

    e_magic = struct.unpack_from("<H", data, 0)[0]
    if e_magic != IMAGE_DOS_SIGNATURE:
        raise PeError("Missing DOS MZ signature.")

    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if e_lfanew + 24 > len(data):
        raise PeError("Invalid e_lfanew offset beyond end of file.")

    nt_sig = struct.unpack_from("<I", data, e_lfanew)[0]
    if nt_sig != IMAGE_NT_SIGNATURE:
        raise PeError("Missing PE\\0\\0 signature.")

    file_hdr_offset = e_lfanew + 4
    (
        machine,
        num_sections,
        _time_date_stamp,
        _ptr_sym_table,
        _num_syms,
        size_of_opt_header,
        _characteristics,
    ) = struct.unpack_from("<HHIIIHH", data, file_hdr_offset)

    if machine != IMAGE_FILE_MACHINE_AMD64:
        raise PeError(
            f"Unsupported Machine 0x{machine:04X}; expected x64 (0x{IMAGE_FILE_MACHINE_AMD64:04X})."
        )

    opt_hdr_offset = file_hdr_offset + 20
    if size_of_opt_header < OPT_DATA_DIR_OFFSET or opt_hdr_offset + size_of_opt_header > len(data):
        raise PeError("Truncated or invalid OptionalHeader.")

    magic = struct.unpack_from("<H", data, opt_hdr_offset)[0]
    if magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC:
        raise PeError(
            f"Unsupported OptionalHeader.Magic 0x{magic:04X}; expected PE32+ (0x{IMAGE_NT_OPTIONAL_HDR64_MAGIC:04X})."
        )

    size_of_initialized_data = struct.unpack_from("<I", data, opt_hdr_offset + 8)[0]
    section_alignment, file_alignment = struct.unpack_from("<II", data, opt_hdr_offset + 32)
    size_of_image, size_of_headers, _checksum = struct.unpack_from("<III", data, opt_hdr_offset + 56)
    num_rva_and_sizes = struct.unpack_from("<I", data, opt_hdr_offset + 108)[0]

    if num_rva_and_sizes <= DIR_IMPORT or size_of_opt_header < OPT_DATA_DIR_OFFSET + (DIR_IMPORT + 1) * 8:
        raise PeError("OptionalHeader does not contain the IMPORT DataDirectory.")

    section_table_offset = opt_hdr_offset + size_of_opt_header
    section_table_end = section_table_offset + num_sections * SECTION_HDR_SIZE
    if section_table_end > len(data):
        raise PeError("Section table extends past end of file.")

    sections: list[SectionHeader] = []
    for idx in range(num_sections):
        off = section_table_offset + idx * SECTION_HDR_SIZE
        name, vsize, va, raw_size, raw_ptr, _pr, _pl, _nr, _nl, chars = struct.unpack_from(
            "<8s6I2HI", data, off
        )
        sections.append(
            SectionHeader(
                index=idx,
                name=name,
                virtual_size=vsize,
                virtual_address=va,
                size_of_raw_data=raw_size,
                pointer_to_raw_data=raw_ptr,
                characteristics=chars,
            )
        )

    return PeInfo(
        e_lfanew=e_lfanew,
        file_hdr_offset=file_hdr_offset,
        num_sections=num_sections,
        size_of_opt_header=size_of_opt_header,
        opt_hdr_offset=opt_hdr_offset,
        size_of_initialized_data=size_of_initialized_data,
        section_alignment=section_alignment,
        file_alignment=file_alignment,
        size_of_image=size_of_image,
        size_of_headers=size_of_headers,
        num_rva_and_sizes=num_rva_and_sizes,
        section_table_offset=section_table_offset,
        sections=sections,
    )


def get_data_directory(data: bytes | bytearray, pe: PeInfo, index: int) -> tuple[int, int]:
    """Read (VirtualAddress/Offset, Size) for a DataDirectory entry, or (0, 0) if absent."""
    if index >= pe.num_rva_and_sizes:
        return (0, 0)
    entry_offset = OPT_DATA_DIR_OFFSET + index * 8
    if entry_offset + 8 > pe.size_of_opt_header:
        return (0, 0)
    return struct.unpack_from("<II", data, pe.opt_hdr_offset + entry_offset)


def set_data_directory(buf: bytearray, pe: PeInfo, index: int, rva: int, size: int) -> None:
    """Write (VirtualAddress/Offset, Size) into a DataDirectory entry."""
    entry_offset = OPT_DATA_DIR_OFFSET + index * 8
    if index >= pe.num_rva_and_sizes or entry_offset + 8 > pe.size_of_opt_header:
        raise PeError(f"DataDirectory[{index}] is not present in OptionalHeader.")
    struct.pack_into("<II", buf, pe.opt_hdr_offset + entry_offset, rva, size)


def rva_to_offset(rva: int, pe: PeInfo) -> int:
    """Translate an RVA to a raw file offset using the PE section table."""
    for sec in pe.sections:
        if sec.pointer_to_raw_data == 0 or sec.size_of_raw_data == 0:
            continue
        span = max(sec.virtual_size, sec.size_of_raw_data)
        if sec.virtual_address <= rva < sec.virtual_address + span:
            rel = rva - sec.virtual_address
            if rel < sec.size_of_raw_data:
                return sec.pointer_to_raw_data + rel
    if rva < pe.size_of_headers:
        return rva
    raise PeError(f"Cannot map RVA 0x{rva:X} to a raw file offset.")


def read_c_string(data: bytes, offset: int) -> str:
    """Read a NUL-terminated ASCII string at file offset."""
    if offset < 0 or offset >= len(data):
        raise PeError(f"String offset 0x{offset:X} out of bounds.")
    end = data.find(b"\x00", offset)
    if end == -1:
        raise PeError(f"Unterminated string at offset 0x{offset:X}.")
    return data[offset:end].decode("ascii", errors="replace")


def read_import_descriptors(data: bytes, pe: PeInfo) -> list[tuple[bytes, str]]:
    """Return list of (raw_20_byte_descriptor, dll_name) from the import directory."""
    import_rva, import_size = get_data_directory(data, pe, DIR_IMPORT)
    if import_rva == 0 or import_size == 0:
        return []

    table_off = rva_to_offset(import_rva, pe)
    descriptors: list[tuple[bytes, str]] = []
    pos = table_off

    while True:
        if pos + IMPORT_DESC_SIZE > len(data):
            raise PeError("Import descriptor table truncated before NUL terminator.")
        raw_desc = data[pos : pos + IMPORT_DESC_SIZE]
        if raw_desc == b"\x00" * IMPORT_DESC_SIZE:
            break
        _oft, _ts, _fwd, name_rva, _ft = struct.unpack("<5I", raw_desc)
        dll_name = read_c_string(data, rva_to_offset(name_rva, pe)) if name_rva else ""
        descriptors.append((raw_desc, dll_name))
        pos += IMPORT_DESC_SIZE

    return descriptors


def has_imported_dll(descriptors: list[tuple[bytes, str]], target_dll: str) -> bool:
    """Check case-insensitively whether target_dll is already in descriptors."""
    needle = target_dll.lower()
    return any(name.lower() == needle for _raw, name in descriptors)


def check_section_header_room(pe: PeInfo) -> None:
    """Ensure there is space for one additional 40-byte section header."""
    section_table_end = pe.section_table_offset + pe.num_sections * SECTION_HDR_SIZE
    needed_end = section_table_end + SECTION_HDR_SIZE

    non_zero_ptrs = [s.pointer_to_raw_data for s in pe.sections if s.pointer_to_raw_data != 0]
    min_raw_ptr = min(non_zero_ptrs) if non_zero_ptrs else pe.size_of_headers

    if needed_end > pe.size_of_headers or needed_end > min_raw_ptr:
        raise PeError(
            "Not enough header space for a new section header "
            f"(need offset 0x{needed_end:X}, SizeOfHeaders=0x{pe.size_of_headers:X}, "
            f"min PointerToRawData=0x{min_raw_ptr:X})."
        )


def handle_overlay(buf: bytearray, pe: PeInfo) -> bytearray:
    """Strip Authenticode overlay if present; fail on any other overlay."""
    raw_ends = [
        s.pointer_to_raw_data + s.size_of_raw_data
        for s in pe.sections
        if s.size_of_raw_data > 0
    ]
    max_raw_end = max(raw_ends) if raw_ends else pe.size_of_headers

    if len(buf) <= max_raw_end:
        # A SECURITY entry pointing inside section data is stale (e.g. left
        # behind when UpdateResource rewrote .rsrc); the signature is already
        # invalid, so drop the dangling pointer.
        sec_offset, sec_size = get_data_directory(buf, pe, DIR_SECURITY)
        if sec_offset and sec_offset < max_raw_end:
            set_data_directory(buf, pe, DIR_SECURITY, 0, 0)
            print(
                f"Warning: cleared stale SECURITY directory (0x{sec_offset:X}/0x{sec_size:X} "
                "points inside section data).",
                file=sys.stderr,
            )
        return buf

    sec_offset, sec_size = get_data_directory(buf, pe, DIR_SECURITY)
    is_pure_signature_overlay = (
        sec_offset != 0
        and sec_size != 0
        and sec_offset >= max_raw_end
        and sec_offset + sec_size == len(buf)
        and buf[max_raw_end:sec_offset] == b"\x00" * (sec_offset - max_raw_end)
    )

    if not is_pure_signature_overlay:
        raise PeError(
            f"Unsupported overlay detected after 0x{max_raw_end:X} "
            f"(file size 0x{len(buf):X}, SECURITY=0x{sec_offset:X}/0x{sec_size:X})."
        )

    del buf[max_raw_end:]
    set_data_directory(buf, pe, DIR_SECURITY, 0, 0)
    print(
        f"Warning: stripped digital signature overlay ({sec_size} bytes at 0x{sec_offset:X}); "
        "DataDirectory[4] cleared.",
        file=sys.stderr,
    )
    return buf


def build_ukimp_section(
    old_descriptors: list[tuple[bytes, str]],
    new_section_va: int,
    dll_name: str,
    export_name: str,
    file_alignment: int,
) -> tuple[bytes, int, int]:
    """Build .ukimp section bytes, returning (padded_bytes, virtual_size, import_table_size)."""
    try:
        dll_ascii = dll_name.encode("ascii")
        export_ascii = export_name.encode("ascii")
    except UnicodeEncodeError as exc:
        raise PeError(f"DLL and export names must be ASCII: {exc}") from exc

    buf = bytearray()

    # 1. Import descriptor table: existing descriptors + 1 new + 20-byte NUL terminator.
    for raw_desc, _name in old_descriptors:
        buf.extend(raw_desc)
    new_desc_off = len(buf)
    buf.extend(b"\x00" * IMPORT_DESC_SIZE)  # placeholder for new descriptor
    buf.extend(b"\x00" * IMPORT_DESC_SIZE)  # NUL terminator
    import_table_size = len(buf)

    def pad_align8() -> int:
        pad = (-len(buf)) % 8
        if pad:
            buf.extend(b"\x00" * pad)
        return len(buf)

    # 2. ILT for the new DLL: [qword RVA(hint/name), qword 0].
    ilt_off = pad_align8()
    buf.extend(b"\x00" * 16)

    # 3. IAT for the new DLL: identical to ILT prior to binding.
    iat_off = pad_align8()
    buf.extend(b"\x00" * 16)

    # 4. IMAGE_IMPORT_BY_NAME: WORD Hint(0) + ASCII export + NUL, even-padded.
    hint_off = pad_align8()
    hint_entry = struct.pack("<H", 0) + export_ascii + b"\x00"
    if len(hint_entry) % 2 != 0:
        hint_entry += b"\x00"
    buf.extend(hint_entry)

    # 5. DLL name: ASCII + NUL.
    dll_name_off = pad_align8()
    buf.extend(dll_ascii + b"\x00")

    virtual_size = len(buf)

    # Backfill RVAs into ILT, IAT, and the new IMAGE_IMPORT_DESCRIPTOR.
    hint_rva = new_section_va + hint_off
    struct.pack_into("<QQ", buf, ilt_off, hint_rva, 0)
    struct.pack_into("<QQ", buf, iat_off, hint_rva, 0)
    struct.pack_into(
        "<5I",
        buf,
        new_desc_off,
        new_section_va + ilt_off,  # OriginalFirstThunk
        0,                         # TimeDateStamp
        0,                         # ForwarderChain
        new_section_va + dll_name_off,  # Name
        new_section_va + iat_off,  # FirstThunk
    )

    raw_size = align_up(virtual_size, file_alignment)
    if raw_size > virtual_size:
        buf.extend(b"\x00" * (raw_size - virtual_size))

    return bytes(buf), virtual_size, import_table_size


def inject_import(
    data: bytes,
    dll_name: str,
    export_name: str,
) -> tuple[bytes, int, int, int, int]:
    """Return (patched_bytes, new_va, virtual_size, raw_size, old_import_count)."""
    pe = parse_pe32_plus(data)
    old_descriptors = read_import_descriptors(data, pe)
    check_section_header_room(pe)

    buf = handle_overlay(bytearray(data), pe)

    if pe.sections:
        max_va_end = max(
            s.virtual_address + max(s.virtual_size, s.size_of_raw_data)
            for s in pe.sections
        )
    else:
        max_va_end = pe.size_of_headers

    new_va = align_up(max_va_end, pe.section_alignment)
    new_raw_ptr = align_up(len(buf), pe.file_alignment)
    if new_raw_ptr > len(buf):
        buf.extend(b"\x00" * (new_raw_ptr - len(buf)))

    section_bytes, virtual_size, import_table_size = build_ukimp_section(
        old_descriptors=old_descriptors,
        new_section_va=new_va,
        dll_name=dll_name,
        export_name=export_name,
        file_alignment=pe.file_alignment,
    )
    raw_size = len(section_bytes)

    # Append new section header in the section table.
    new_hdr_off = pe.section_table_offset + pe.num_sections * SECTION_HDR_SIZE
    struct.pack_into(
        "<8s6I2HI",
        buf,
        new_hdr_off,
        NEW_SECTION_NAME,
        virtual_size,
        new_va,
        raw_size,
        new_raw_ptr,
        0,  # PointerToRelocations
        0,  # PointerToLinenumbers
        0,  # NumberOfRelocations
        0,  # NumberOfLinenumbers
        UKIMP_CHARACTERISTICS,
    )

    # Update DataDirectory[1] (IMPORT) and clear DataDirectory[11] (BOUND_IMPORT) if set.
    set_data_directory(buf, pe, DIR_IMPORT, new_va, import_table_size)
    bound_rva, bound_size = get_data_directory(buf, pe, DIR_BOUND_IMPORT)
    if bound_rva != 0 or bound_size != 0:
        set_data_directory(buf, pe, DIR_BOUND_IMPORT, 0, 0)

    # Update NumberOfSections, SizeOfInitializedData, SizeOfImage, and CheckSum.
    struct.pack_into("<H", buf, pe.file_hdr_offset + 2, pe.num_sections + 1)
    new_init_data = (pe.size_of_initialized_data + raw_size) & 0xFFFFFFFF
    struct.pack_into("<I", buf, pe.opt_hdr_offset + 8, new_init_data)
    new_size_of_image = align_up(new_va + virtual_size, pe.section_alignment)
    struct.pack_into("<I", buf, pe.opt_hdr_offset + 56, new_size_of_image)
    struct.pack_into("<I", buf, pe.opt_hdr_offset + 64, 0)  # CheckSum = 0

    buf.extend(section_bytes)
    return bytes(buf), new_va, virtual_size, raw_size, len(old_descriptors)


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Inject a DLL import into a PE32+ (x64) executable."
    )
    parser.add_argument("exe", help="Path to the target PE32+ executable.")
    parser.add_argument(
        "--dll",
        default="ukpatch.dll",
        help="DLL filename to inject (default: ukpatch.dll).",
    )
    parser.add_argument(
        "--export",
        default="UkPatchLoad",
        help="Exported symbol name to import from the DLL (default: UkPatchLoad).",
    )
    parser.add_argument(
        "--out",
        default=None,
        help="Write patched executable to this path instead of patching in-place.",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Check whether the DLL is already imported without modifying any files.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)

    try:
        with open(args.exe, "rb") as f:
            data = f.read()
    except OSError as exc:
        print(f"Error reading '{args.exe}': {exc}", file=sys.stderr)
        return 2

    try:
        pe = parse_pe32_plus(data)
        descriptors = read_import_descriptors(data, pe)
        imported = has_imported_dll(descriptors, args.dll)

        if args.check:
            if imported:
                print(f"{args.exe}: '{args.dll}' is already imported.")
                return 0
            print(f"{args.exe}: '{args.dll}' is NOT imported.")
            return 1

        if imported:
            print(f"{args.exe}: '{args.dll}' already imported.")
            return 0

        patched, new_va, virtual_size, raw_size, old_count = inject_import(
            data=data,
            dll_name=args.dll,
            export_name=args.export,
        )
    except PeError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 2

    backup_note = "none (--out specified)"
    if args.out:
        out_path = args.out
    else:
        out_path = args.exe
        bak_path = f"{args.exe}.pre-loader.bak"
        if not os.path.exists(bak_path):
            try:
                shutil.copy2(args.exe, bak_path)
            except OSError as exc:
                print(f"Error creating backup '{bak_path}': {exc}", file=sys.stderr)
                return 2
            backup_note = bak_path
        else:
            backup_note = f"{bak_path} (existing)"

    try:
        with open(out_path, "wb") as f:
            f.write(patched)
    except OSError as exc:
        print(f"Error writing '{out_path}': {exc}", file=sys.stderr)
        return 2

    sec_name = NEW_SECTION_NAME.rstrip(b"\x00").decode("ascii")
    print(f"Injected '{args.dll}' (!{args.export}) into '{out_path}':")
    print(f"  Section      : {sec_name}")
    print(f"  RVA          : 0x{new_va:08X}")
    print(f"  Size         : VirtualSize={virtual_size} bytes, SizeOfRawData={raw_size} bytes")
    print(f"  Old imports  : {old_count}")
    print(f"  Backup       : {backup_note}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
