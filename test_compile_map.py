#!/usr/bin/env python3
import importlib.util
import struct
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('compiler_under_test', ROOT/'compile_map.py')
compiler = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compiler)


def fixture():
    vertices = [(0,0),(0,128),(128,128),(128,0),(256,128),(256,0)]
    # Clockwise boundaries; linedef 2 is the reciprocal portal.
    lines = [(0,1,1,0,0,0,65535),(1,2,1,0,0,1,65535),(2,3,4,0,0,2,3),
             (3,0,1,0,0,4,65535),(2,4,1,0,0,5,65535),(4,5,1,0,0,6,65535),(5,3,1,0,0,7,65535)]
    sides = [(0,0,b'-',b'-',b'-',s) for s in (0,0,0,1,0,1,1,1)]
    sectors = [(0,128,b'OWN',b'OWN',192,0,0)]*2
    segs = [(0,1,0,0,0,0),(1,2,0,1,0,0),(2,3,0,2,0,0),(3,0,0,3,0,0),
            (3,2,0,2,1,0),(2,4,0,4,0,0),(4,5,0,5,0,0),(5,3,0,6,0,0)]
    pack = lambda fmt, rows: b''.join(struct.pack(fmt,*r) for r in rows)
    return [('MAP01',b''),('THINGS',pack('<5h',[(64,64,0,1,7)])),('LINEDEFS',pack('<7H',lines)),
            ('SIDEDEFS',pack('<hh8s8s8sH',sides)),('VERTEXES',pack('<hh',vertices)),('SEGS',pack('<6H',segs)),
            ('SSECTORS',pack('<2H',[(4,0),(4,4)])),
            ('NODES',pack('<12h2H',[(128,0,0,128,0,0,0,0,0,0,0,0,0x8001,0x8000)])),
            ('SECTORS',pack('<hh8s8shhh',sectors))]


def wad(entries):
    body = bytearray(b'PWAD'+b'\0'*8); directory = bytearray()
    for name,data in entries:
        directory += struct.pack('<II8s',len(body),len(data),name.encode())
        body += data
    struct.pack_into('<II',body,4,len(entries),len(body))
    return body+directory


class CompilerTests(unittest.TestCase):
    def compile(self, entries, **kwargs):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)/'input.wad'; p.write_bytes(wad(entries))
            return compiler.compile_wad(p,**kwargs)

    def test_two_original_rooms(self):
        text,r = self.compile(fixture())
        self.assertEqual(r['subsectors'],2)
        self.assertEqual(r['pvs_visible_pairs'],4)
        self.assertIn('const MapInfo',text)

    def test_real_wad(self):
        _,r = compiler.compile_wad(ROOT/'map01.wad',preview=True)
        self.assertEqual((r['sectors'],r['subsectors'],r['bsp_depth']),(82,204,17))

    def test_explicit_preview(self):
        with self.assertRaises(compiler.MapError):
            compiler.compile_wad(ROOT/'map01.wad')

    def test_short_records(self):
        for name in ('LINEDEFS','SIDEDEFS','VERTEXES','SEGS','SSECTORS','NODES','SECTORS','THINGS'):
            entries = [(n,b+b'x' if n==name else b) for n,b in fixture()]
            with self.subTest(name=name), self.assertRaises(compiler.MapError):
                self.compile(entries)

    def test_bad_refs(self):
        for name,offset,fmt,value in [('SEGS',0,'H',65535),('SEGS',6,'H',500),('SEGS',8,'H',2),
                                      ('SIDEDEFS',28,'H',500),('LINEDEFS',10,'H',65535),
                                      ('SSECTORS',2,'H',500),('NODES',24,'H',0),('NODES',24,'H',0x8fff)]:
            entries = []
            for n,b in fixture():
                if n==name:
                    b=bytearray(b); struct.pack_into('<'+fmt,b,offset,value)
                entries.append((n,b))
            with self.subTest(name=name,offset=offset,value=value), self.assertRaises(compiler.MapError):
                self.compile(entries)

    def test_unsupported_formats(self):
        for name in ('TEXTMAP','BEHAVIOR'):
            with self.assertRaises(compiler.MapError):
                self.compile(fixture()+[(name,b'')])

    def test_bad_directory(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'input.wad'; p.write_bytes(b'PWAD'+struct.pack('<II',9,0xffffffff))
            with self.assertRaises(compiler.MapError): compiler.compile_wad(p)

    def test_all_visible_diagnostic(self):
        _,r=compiler.compile_wad(ROOT/'map01.wad',preview=True,all_visible=True)
        self.assertEqual(r['pvs_visible_pairs'],82*82)


if __name__=='__main__':
    unittest.main()
