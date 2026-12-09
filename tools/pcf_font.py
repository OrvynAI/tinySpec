"""WenQuanYi PCF decoder retained for the original 12px UI face."""
from __future__ import annotations
import io
import struct
import re
import tarfile
import tempfile
from pathlib import Path
from dataclasses import dataclass

def set_packed_bit(bitmap, width, x, y):
    index = y * width + x
    bitmap[index // 8] |= 0x80 >> (index % 8)

PCF_MAGIC = b"\x01fcp"
PCF_PROPERTIES = 0x01
PCF_METRICS = 0x04
PCF_BITMAPS = 0x08
PCF_BDF_ENCODINGS = 0x20
PCF_ACCELERATORS = 0x02
PCF_BDF_ACCELERATORS = 0x100
PCF_COMPRESSED_METRICS = 0x100


@dataclass(frozen=True)
class GlyphBitmap:
    codepoint: int
    width: int
    height: int
    x_offset: int
    y_offset: int
    x_advance: int
    bitmap: bytes


@dataclass(frozen=True)
class BitmapFontSource:
    path: Path
    pixel_size: int
    bold: bool


class PcfFont:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.data = path.read_bytes()
        if self.data[:4] != PCF_MAGIC:
            raise ValueError(f"not a PCF font: {path}")

        self.tables = self._read_table_directory()
        self.metrics = self._read_metrics()
        self.encoding = self._read_encoding_table()
        self.bitmap_format, self.bitmap_offsets, self.bitmap_blob = self._read_bitmap_table()
        self.properties = self._read_properties()
        self.font_ascent, self.font_descent = self._read_accelerators()
        self.baseline = self.font_ascent if self.font_ascent > 0 else max((metric[3] for metric in self.metrics), default=0)
        self.max_height = (
            self.font_ascent + self.font_descent
            if (self.font_ascent > 0 or self.font_descent > 0)
            else max((metric[3] + metric[4] for metric in self.metrics), default=0)
        )
        self.max_width = max((metric[1] - metric[0] for metric in self.metrics), default=0)
        self.pixel_size = self._resolve_pixel_size()

    def _read_table_directory(self) -> dict[int, tuple[int, int, int]]:
        count = struct.unpack_from("<I", self.data, 4)[0]
        offset = 8
        tables: dict[int, tuple[int, int, int]] = {}

        for _ in range(count):
            entry_type, fmt, size, entry_offset = struct.unpack_from("<IIII", self.data, offset)
            tables[entry_type] = (fmt, size, entry_offset)
            offset += 16

        return tables

    @staticmethod
    def _endian(fmt: int) -> str:
        return ">" if (fmt & 0x04) else "<"

    def _read_u32(self, offset: int, fmt: int) -> int:
        return struct.unpack_from(f"{self._endian(fmt)}I", self.data, offset)[0]

    def _read_u16(self, offset: int, fmt: int) -> int:
        return struct.unpack_from(f"{self._endian(fmt)}H", self.data, offset)[0]

    def _read_s16(self, offset: int, fmt: int) -> int:
        return struct.unpack_from(f"{self._endian(fmt)}h", self.data, offset)[0]

    def _read_s32(self, offset: int, fmt: int) -> int:
        return struct.unpack_from(f"{self._endian(fmt)}i", self.data, offset)[0]

    def _read_properties(self) -> dict[str, int | str]:
        table = self.tables.get(PCF_PROPERTIES)
        if table is None:
            return {}

        fmt, _, offset = table
        cursor = offset + 4
        prop_count = self._read_u32(cursor, fmt)
        cursor += 4

        entries: list[tuple[int, int, int]] = []
        for _ in range(prop_count):
            name_offset = self._read_u32(cursor, fmt)
            is_string = self.data[cursor + 4]
            value = self._read_u32(cursor + 5, fmt)
            entries.append((name_offset, is_string, value))
            cursor += 9

        cursor = (cursor + 3) & ~0x03
        string_size = self._read_u32(cursor, fmt)
        cursor += 4
        string_block = self.data[cursor : cursor + string_size]
        properties: dict[str, int | str] = {}

        for name_offset, is_string, value in entries:
            name = self._read_c_string(string_block, name_offset)
            if is_string:
                properties[name] = self._read_c_string(string_block, value)
            else:
                properties[name] = value

        return properties

    def _read_metrics(self) -> list[tuple[int, int, int, int, int]]:
        table = self.tables.get(PCF_METRICS)
        if table is None:
            raise ValueError(f"PCF font missing metrics table: {self.path}")

        fmt, _, offset = table
        cursor = offset + 4
        metrics: list[tuple[int, int, int, int, int]] = []

        if fmt & PCF_COMPRESSED_METRICS:
            count = self._read_u16(cursor, fmt)
            cursor += 2
            for _ in range(count):
                left = self.data[cursor] - 0x80
                right = self.data[cursor + 1] - 0x80
                advance = self.data[cursor + 2] - 0x80
                ascent = self.data[cursor + 3] - 0x80
                descent = self.data[cursor + 4] - 0x80
                cursor += 5
                metrics.append((left, right, advance, ascent, descent))
            return metrics

        count = self._read_u32(cursor, fmt)
        cursor += 4
        for _ in range(count):
            left = self._read_s16(cursor, fmt)
            right = self._read_s16(cursor + 2, fmt)
            advance = self._read_s16(cursor + 4, fmt)
            ascent = self._read_s16(cursor + 6, fmt)
            descent = self._read_s16(cursor + 8, fmt)
            cursor += 12
            metrics.append((left, right, advance, ascent, descent))

        return metrics

    def _read_accelerators(self) -> tuple[int, int]:
        table = self.tables.get(PCF_BDF_ACCELERATORS) or self.tables.get(PCF_ACCELERATORS)
        if table is None:
            return 0, 0

        fmt, _, offset = table
        cursor = offset + 4
        cursor += 8
        font_ascent = self._read_s32(cursor, fmt)
        font_descent = self._read_s32(cursor + 4, fmt)
        return font_ascent, font_descent

    def _read_encoding_table(self) -> dict[int, int]:
        table = self.tables.get(PCF_BDF_ENCODINGS)
        if table is None:
            raise ValueError(f"PCF font missing encoding table: {self.path}")

        fmt, _, offset = table
        cursor = offset + 4
        min_char = self._read_u16(cursor, fmt)
        max_char = self._read_u16(cursor + 2, fmt)
        min_byte = self._read_u16(cursor + 4, fmt)
        max_byte = self._read_u16(cursor + 6, fmt)
        cursor += 10

        columns = max_char - min_char + 1
        rows = max_byte - min_byte + 1
        encoding: dict[int, int] = {}

        for byte1 in range(rows):
            for byte2 in range(columns):
                glyph_index = self._read_u16(cursor, fmt)
                cursor += 2
                if glyph_index == 0xFFFF:
                    continue
                codepoint = ((min_byte + byte1) << 8) | (min_char + byte2)
                encoding[codepoint] = glyph_index

        return encoding

    def _read_bitmap_table(self) -> tuple[int, list[int], bytes]:
        table = self.tables.get(PCF_BITMAPS)
        if table is None:
            raise ValueError(f"PCF font missing bitmap table: {self.path}")

        fmt, _, offset = table
        cursor = offset + 4
        glyph_count = self._read_u32(cursor, fmt)
        cursor += 4
        offsets = [self._read_u32(cursor + index * 4, fmt) for index in range(glyph_count)]
        cursor += glyph_count * 4
        bitmap_sizes = [self._read_u32(cursor + index * 4, fmt) for index in range(4)]
        cursor += 16
        pad_index = fmt & 0x03
        bitmap_blob = self.data[cursor : cursor + bitmap_sizes[pad_index]]
        return fmt, offsets, bitmap_blob

    def _resolve_pixel_size(self) -> int:
        value = self.properties.get("PIXEL_SIZE")
        if isinstance(value, int) and value > 0:
            return value
        return self.max_height

    @staticmethod
    def _read_c_string(blob: bytes, offset: int) -> str:
        end = blob.find(b"\x00", offset)
        if end < 0:
            end = len(blob)
        return blob[offset:end].decode("latin-1", errors="ignore")

    @staticmethod
    def _align_up(value: int, align: int) -> int:
        return ((value + align - 1) // align) * align

    def glyph_for_codepoint(self, codepoint: int) -> GlyphBitmap | None:
        glyph_index = self.encoding.get(codepoint)
        if glyph_index is None or glyph_index >= len(self.metrics):
            return None

        left, right, advance, ascent, descent = self.metrics[glyph_index]
        width = max(0, right - left)
        height = max(0, ascent + descent)
        bitmap = b""

        if width > 0 and height > 0:
            src_offset = self.bitmap_offsets[glyph_index]
            row_bytes = self._align_up((width + 7) // 8, 1 << (self.bitmap_format & 0x03))
            bitmap = self._extract_glyph_bitmap(src_offset, row_bytes, width, height)

        x_advance = advance if advance > 0 else max(width, 1)
        return GlyphBitmap(
            codepoint=codepoint,
            width=width,
            height=height,
            x_offset=left,
            y_offset=-descent,
            x_advance=x_advance,
            bitmap=bitmap,
        )

    def _extract_glyph_bitmap(self, src_offset: int, row_bytes: int, width: int, height: int) -> bytes:
        msb_first = (self.bitmap_format & 0x08) != 0
        packed = bytearray((width * height + 7) // 8)

        for y in range(height):
            row = self.bitmap_blob[src_offset + y * row_bytes : src_offset + (y + 1) * row_bytes]
            for x in range(width):
                byte = row[x // 8]
                bit = x & 0x07
                mask = (0x80 >> bit) if msb_first else (0x01 << bit)
                if byte & mask:
                    set_packed_bit(packed, width, x, y)

        return bytes(packed)

