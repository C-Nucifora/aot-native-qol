"""Synthetic checks for the asset tooling, run by tools/check_portable.sh.

Every input is built here in memory; no game file is read and nothing is
written. Pillow and NumPy are replaced by empty modules: the functions checked
here never use them, so these checks need only the standard library.
"""
import hashlib
import io
import json
import re
import struct
import sys
import types
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tools' / 'assets')]
pil = types.ModuleType('PIL')
pil.Image = types.ModuleType('PIL.Image')
pil.ImageFilter = types.ModuleType('PIL.ImageFilter')
sys.modules.update({'PIL': pil, 'PIL.Image': pil.Image, 'PIL.ImageFilter': pil.ImageFilter,
                    'numpy': types.ModuleType('numpy')})
import asset_format  # noqa: E402
import build_resolution_assets  # noqa: E402
import glyph_helpers  # noqa: E402


class MemoryPath:
    """Just enough of pathlib.Path for the tools, kept in a dict."""
    def __init__(self, files, name):
        self.files, self.name = files, name

    def __truediv__(self, part):
        return MemoryPath(self.files, self.name + '/' + part)

    def read_bytes(self):
        return self.files[self.name]

    def write_bytes(self, data):
        self.files[self.name] = bytes(data)

    def write_text(self, text):
        self.files[self.name] = text

    def mkdir(self, parents=False, exist_ok=False):
        pass

    def open(self, mode):
        assert mode == 'rb'
        return io.BytesIO(self.files[self.name])


def texture(expanded, payload=None):
    height = 2048 if expanded else 1024
    size = 56 + 2048 * height
    header = struct.pack('<14I', 0x47315447, 0x30303630, size, 32, 1, 10, 0, 0, 4,
                         0x00bb5b10 if expanded else 0x00ab5b10, 0x10211000, 12, 0, 0x01000000)
    return header + (payload if payload is not None else bytes(range(256)) * (2048 * height // 256))


def layout(expanded):
    count = 65 if expanded else 61
    records = [((i % 5) * 400, (i // 5) * 64, 348, 60) for i in range(61)]
    records += [(i * 352, 1024, 348, 60) for i in range(count - 61)]
    return struct.pack('<8I', 0x58595748, 32, 0, 0, 16, count, 16, 4) + \
        b''.join(struct.pack('<4I', *r) for r in records)


def c_value(expression):
    return eval(re.sub(r'(?<=[0-9a-fA-F])u\b', '', expression.strip()), {'__builtins__': {}})


class AssetFormat(unittest.TestCase):
    def test_both_variants_accepted(self):
        asset_format.validate(texture(False), layout(False))
        asset_format.validate(texture(True), layout(True), expanded=True)

    def test_sizes_are_exact(self):
        g, h = texture(False), layout(False)
        for bad in ((g + b'\0', h), (g[:-1], h), (g, h + b'\0'), (g, h[:-1]), (texture(True), layout(True))):
            with self.assertRaises(ValueError):
                asset_format.validate(*bad)

    def test_every_header_field_is_fixed(self):
        g, h = texture(False), layout(False)
        for word in range(14):
            bad = bytearray(g); bad[4 * word] ^= 1
            with self.assertRaises(ValueError):
                asset_format.validate(bytes(bad), h)
        for word in range(8):
            bad = bytearray(h); bad[4 * word] ^= 1
            with self.assertRaises(ValueError):
                asset_format.validate(g, bytes(bad))

    def test_record_bounds(self):
        g, h = texture(False), layout(False)
        def check(record, ok, index=7):
            bad = bytearray(h); struct.pack_into('<4I', bad, 32 + 16 * index, *record)
            if ok:
                asset_format.validate(g, bytes(bad))
            else:
                with self.assertRaises(ValueError):
                    asset_format.validate(g, bytes(bad))
        check((2048, 0, 0, 0), True); check((2049, 0, 0, 0), False)
        check((0, 1024, 0, 0), True); check((0, 1025, 0, 0), False)
        check((100, 0, 1948, 0), True); check((100, 0, 1949, 0), False)
        check((0, 100, 0, 924), True); check((0, 100, 0, 925), False)

    def test_new_labels_are_348_by_60(self):
        g, h = texture(True), layout(True)
        for index in (61, 64):
            for record in ((0, 1024, 348, 61), (0, 1024, 347, 60)):
                bad = bytearray(h); struct.pack_into('<4I', bad, 32 + 16 * index, *record)
                with self.assertRaises(ValueError):
                    asset_format.validate(g, bytes(bad), expanded=True)

    def test_native_loader_constants_match(self):
        """The C loader repeats the expanded header and sizes; they must agree."""
        assets = (ROOT / 'src' / 'native_assets.c').read_text()
        startup = (ROOT / 'src' / 'startup.c').read_text()
        def array(name):
            body = re.search(name + r'\[\d+\]=\{([^}]*)\}', assets)[1]
            return [c_value(x) for x in body.split(',')]
        g = struct.pack('<14I', *array('texture_header')) + bytes(2048 * 2048)
        h = struct.pack('<8I', *array('layout_header')) + layout(True)[32:]
        asset_format.validate(g, h, expanded=True)
        sizes = re.search(r'ng!=([^|]+)\|\|\s*nh!=([^)]+)\)', assets)
        self.assertEqual((c_value(sizes[1]), c_value(sizes[2])), (len(g), len(h)))
        loads = re.findall(r'aot_file_load_exact\(\w+_path,([^,]+),', startup)
        self.assertEqual([c_value(x) for x in loads], [len(g), len(h)])


class ResolutionPacker(unittest.TestCase):
    def tiles(self):
        return [b''.join(bytes([16 * i + row]) * (88 * 16) for row in range(16)) for i in range(4)]

    def test_four_labels_packed_below_the_original_rows(self):
        g, h, tiles = texture(False), layout(False), self.tiles()
        files = {'/g': g, '/h': h, **{'/t%d' % i: t for i, t in enumerate(tiles)}}
        build_resolution_assets.build(MemoryPath(files, '/g'), MemoryPath(files, '/h'),
                                      [MemoryPath(files, '/t%d' % i) for i in range(4)], MemoryPath(files, '/out'))
        out_g, out_h = files['/out/UIOption.g1t'], files['/out/UIOptionLayout.bin']
        asset_format.validate(out_g, out_h, expanded=True)
        self.assertEqual(out_g[56:len(g)], g[56:])
        self.assertEqual(out_h[32:32 + 61 * 16], h[32:])
        for i in range(4):
            for row in range(16):
                at = 56 + ((256 + row) * 512 + i * 88) * 16
                self.assertEqual(out_g[at:at + 88 * 16], tiles[i][row * 88 * 16:(row + 1) * 88 * 16])
            self.assertEqual(struct.unpack_from('<4I', out_h, 32 + 16 * (61 + i)), (i * 352, 1024, 348, 60))
        after = 56 + 272 * 512 * 16
        self.assertEqual(out_g[after:], bytes(len(out_g) - after))
        manifest = json.loads(files['/out/asset-manifest.json'])
        self.assertEqual((manifest['records'], manifest['texture_sha256'], manifest['layout_sha256']),
                         (65, hashlib.sha256(out_g).hexdigest(), hashlib.sha256(out_h).hexdigest()))

    def test_wrong_tile_size_refused(self):
        tiles = self.tiles(); tiles[2] = tiles[2][:-1]
        files = {'/g': texture(False), '/h': layout(False), **{'/t%d' % i: t for i, t in enumerate(tiles)}}
        with self.assertRaises(AssertionError):
            build_resolution_assets.build(MemoryPath(files, '/g'), MemoryPath(files, '/h'),
                                          [MemoryPath(files, '/t%d' % i) for i in range(4)], MemoryPath(files, '/out'))
        self.assertNotIn('/out/UIOption.g1t', files)


def stored(data, chunk=32768, terminator=b'\0\0\0\0'):
    raw = struct.pack('<I', len(data))
    for at in range(0, len(data), chunk):
        piece = zlib.compress(data[at:at + chunk])
        raw += struct.pack('<I', len(piece)) + piece
    return raw + terminator


class DecodeSlot(unittest.TestCase):
    data = bytes((i * 31 + 7) & 0xff for i in range(70000))

    def bad(self, raw, total):
        with self.assertRaises(ValueError):
            glyph_helpers.decode_slot(raw, total)

    def test_chunks_and_passthrough(self):
        self.assertEqual(glyph_helpers.decode_slot(stored(self.data), len(self.data)), self.data)
        self.assertEqual(glyph_helpers.decode_slot(b'abc', 0), b'abc')

    def test_sizes_and_totals(self):
        raw = stored(self.data)
        self.bad(b'', 0)
        self.bad(raw, len(self.data) + 1)
        self.bad(struct.pack('<I', len(self.data) + 1) + raw[4:], len(self.data))
        self.bad(raw, -1)
        self.bad(b'\x10\x00', 16)

    def test_chunk_framing(self):
        raw = stored(self.data)
        first = struct.unpack_from('<I', raw, 4)[0]
        self.bad(raw[:6], len(self.data))
        self.bad(raw[:4] + b'\0\0\0\0' + raw[8:], len(self.data))
        self.bad(raw[:4] + struct.pack('<I', len(raw)) + raw[8:], len(self.data))
        self.bad(raw[:8] + b'\xff' + raw[9:], len(self.data))
        # A chunk that inflates short, long, or with data after its stream.
        self.bad(stored(self.data, chunk=32767), len(self.data))
        self.bad(stored(self.data, chunk=32769), len(self.data))
        piece = zlib.compress(self.data[:32768]) + b'x'
        tail = raw[8 + first:]
        self.bad(raw[:4] + struct.pack('<I', len(piece)) + piece + tail, len(self.data))

    def test_terminator(self):
        self.bad(stored(self.data, terminator=b''), len(self.data))
        self.bad(stored(self.data, terminator=b'\1\0\0\0'), len(self.data))
        self.bad(stored(self.data) + b'\0', len(self.data))

    def test_size_limit(self):
        limit = glyph_helpers.MAX_ASSET_BYTES
        try:
            glyph_helpers.MAX_ASSET_BYTES = 64
            self.assertEqual(glyph_helpers.decode_slot(bytes(64), 0), bytes(64))
            self.bad(bytes(65), 0)
            self.bad(stored(bytes(65)), 65)
        finally:
            glyph_helpers.MAX_ASSET_BYTES = limit


class ReadSlot(unittest.TestCase):
    count = 5352
    table_end = 16 + 5352 * 16

    def archive(self, entries=None, data=b'payload!'):
        first = (self.table_end + 2047) // 2048
        table = [(first, 0, len(data), 0)] * self.count if entries is None else entries
        body = struct.pack('<4I', 491001, self.count, 2048, 0) + b''.join(struct.pack('<4I', *e) for e in table)
        return body + bytes(first * 2048 - len(body)) + data

    def read(self, archive, slot):
        return glyph_helpers.read_slot(MemoryPath({'/a': archive}, '/a'), slot)

    def test_selected_slot(self):
        first = (self.table_end + 2047) // 2048
        entries = [(first, 0, 8, 0)] * self.count
        entries[77] = (first + 1, 0, 3, 0)
        archive = self.archive(entries, b'payload!' + bytes(2040) + b'abc')
        self.assertEqual(self.read(archive, 0), b'payload!')
        self.assertEqual(self.read(archive, 77), b'abc')

    def test_refusals(self):
        good = self.archive()
        for archive, slot in ((b'\x00' + good[1:], 0), (good[:self.table_end - 1], 0), (good, -1), (good, self.count)):
            with self.assertRaises(ValueError):
                self.read(archive, slot)
        first = (self.table_end + 2047) // 2048
        size = len(good)
        # Any bad extent in the table is refused, whichever slot is selected.
        for entry in ((0, 0, 8, 0), (first, 0, 0, 0), (first - 1, 0, 8, 0),
                      (size // 2048 + 1, 0, 1, 0), (first, 0, size - first * 2048 + 1, 0)):
            entries = [(first, 0, 8, 0)] * self.count
            entries[4000] = entry
            with self.assertRaises(ValueError):
                self.read(self.archive(entries), 0)

    def test_oversized_selection(self):
        limit = glyph_helpers.MAX_ASSET_BYTES
        try:
            glyph_helpers.MAX_ASSET_BYTES = 4
            with self.assertRaises(ValueError):
                self.read(self.archive(), 0)
        finally:
            glyph_helpers.MAX_ASSET_BYTES = limit


if __name__ == '__main__':
    unittest.main(verbosity=1)
