#!/usr/bin/env python3
import importlib.util
import struct
import tempfile
import unittest
import ast
import re
from fractions import Fraction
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

    def test_offline_solid_shadow(self):
        vertices = [(100,1000),(100,-1000),(300,-20),(300,20)]
        sectors = [(0,128,192)]
        segs = [(0,1,0,-1,0),(2,3,0,-1,0)]
        leaves = [(0,1,0),(1,1,0)]
        poly = [(Fraction(x),Fraction(y)) for x,y in [(-4,-4),(4,-4),(4,4),(-4,4)]]
        vis = compiler._vis.VisibilityCompiler(vertices,sectors,segs,leaves,[],1024)
        self.assertTrue(vis.hidden(1,0,vis.compile_region(poly,[0,1])))
        disabled = compiler._vis.VisibilityCompiler(vertices,sectors,segs,leaves,[],1024,False)
        self.assertFalse(disabled.hidden(1,0,disabled.compile_region(poly,[0,1])))
        self.assertFalse(vis.hidden(1,0,vis.compile_region(poly,[1,0])))
        # Occluders outside the runtime distance cutoff cannot cast shadows.
        capped = compiler._vis.VisibilityCompiler(vertices,sectors,segs,leaves,[],50)
        self.assertFalse(capped.hidden(1,0,capped.compile_region(poly,[0,1])))
        # A camera envelope crossing the wall must retain the target.
        crossing = [(Fraction(x),Fraction(y)) for x,y in [(0,-4),(200,-4),(200,4),(0,4)]]
        self.assertFalse(vis.hidden(1,0,vis.compile_region(crossing,[0,1])))
        # Two-sided windows, including height-closed ones, are never blockers.
        for back in [(16,112,192),(128,128,192)]:
            window = compiler._vis.VisibilityCompiler(vertices,sectors+[back],
                       [(0,1,0,1,0),segs[1]],leaves,[],1024)
            self.assertFalse(window.hidden(1,0,window.compile_region(poly,[0,1])))

    def test_precompiled_lod_mesh(self):
        vertices = [(i*32,y) for i in range(5) for y in (0,64)]
        sectors = [(i*16,128,192) for i in range(5)]
        segs = [(2*i,2*i+1,i,i+1,0) for i in range(4)]
        segs += [(2*i+1,2*i,i+1,i,0) for i in range(4)]
        leaves = [(i,1,segs[i][2]) for i in range(len(segs))]
        runs = [dict(sectors=list(range(5)),axis=0,planes=[0,32,64,96])]
        lod = compiler._lod.compile_lod(vertices,sectors,segs,leaves,runs,32)
        # A four-riser flight becomes a single full-height far riser.
        self.assertEqual(lod['sectors'][1][0],0)
        self.assertEqual(lod['sectors'][2][0],64)
        self.assertEqual(lod['sectors'][3][0],64)
        self.assertEqual(lod['sectors'][4][0],64)
        self.assertEqual(lod['proxies'][0]['near_risers'],4)
        self.assertEqual(lod['proxies'][0]['far_risers'],1)
        self.assertEqual(lod['groups'][0]['near_segments'],8)
        self.assertEqual(lod['groups'][0]['far_segments'],2)
        self.assertEqual(lod['segs'],[1,5])  # Both orientations of the one proxy riser.
        self.assertEqual(lod['leaf_group'][1],lod['leaf_group'][5])
        self.assertEqual(len(lod['boxes']),1)
        disabled = compiler._lod.compile_lod(vertices,sectors,segs,leaves,runs,0)
        self.assertFalse(disabled['segs'])
        self.assertFalse(disabled['ranges'])
        with self.assertRaises(ValueError):
            compiler._lod.compile_lod(vertices,sectors,segs,leaves,runs,-1)

    def test_lod_window_lips(self):
        lod = compiler._lod.compile_lod([(0,0),(0,64)],[(0,128,192),(8,120,192)],
                                      [(0,1,0,1,0)],[(0,1,0)],[],512)
        self.assertEqual(lod['flags'],[3])
        self.assertEqual(lod['segs'],[0])  # Keep the portal, never a solid proxy.
        self.assertEqual(lod['windows'],1)

    def test_render_list_arrangement(self):
        # Off-path partitions cross other leaves: one order per old leaf is
        # insufficient. Include oblique, duplicate and opposite split lines.
        nodes = [(0,0,1,1,(0x8000,0x8001)),
                 (0,2,1,0,(0x8002,0x8003)),
                 (0,0,0,1,(0,1)),
                 (0,0,-1,-1,(0x8004,2))]
        leaves = [(i,1,0) for i in range(5)]
        data = compiler.compile_render_lists(nodes,leaves,3)
        def side(node,x,y):
            a,b,dx,dy,_ = node
            return int(dx*(y-b)-dy*(x-a)>0)
        def oracle(ref,x,y):
            if ref & 0x8000:
                return [ref & 0x7fff]
            children = nodes[ref][4]
            near = side(nodes[ref],x,y)
            return oracle(children[near],x,y)+oracle(children[near^1],x,y)
        positions = [(x,y) for x in range(-12,13) for y in range(-12,13)]
        positions += [(x,y) for x in (-8192,8192) for y in (-8192,8192)]
        for x,y in positions:
            ref = data['root']
            while not ref & 0x80000000:
                node,children = data['locator'][ref]
                ref = children[side(nodes[node],x,y)]
            first,count = data['regions'][ref & 0x7fffffff]
            actual = []
            for chunk in data['region_chunks'][first:first+count]:
                start,length = data['chunks'][chunk]
                actual += data['chunk_leaves'][start:start+length]
            self.assertEqual(actual,oracle(3,x,y),(x,y))
        self.assertLess(data['depth'],len(nodes)+1)
        single = compiler.compile_render_lists([],[(0,1,0)],0x8000)
        self.assertEqual(single['root'],0x80000000)
        self.assertEqual(single['chunk_leaves'],[0])

    def test_render_list_masks_are_conservative(self):
        vertices = [(0,-10),(0,10),(3000,-10),(3000,10)]
        segs = [(0,1,0,-1,0),(3,2,0,-1,0)]
        leaves = [(0,1,0),(1,1,0)]
        nodes = [(0,0,0,1,(0x8000,0x8001))]
        boxes = [(-4,-14,4,14),(2996,-14,3004,14)]
        data = compiler.compile_render_lists(nodes,leaves,0,vertices,segs,[(0,128,192)],boxes)
        positions = [(x,y) for x in (-8192,-1024,-1,0,1,1024,2996,3000,8192)
                     for y in (-8192,-10,0,10,8192)]
        for x,y in positions:
            ref = data['root']
            while not ref & 0x80000000:
                node,children = data['locator'][ref]
                nx,ny,dx,dy,_ = nodes[node]
                ref = children[int(dx*(y-ny)-dy*(x-nx)>0)]
            facing,near = data['region_masks'][ref & 0x7fffffff]
            for leaf,(a,b,*_) in enumerate(segs):
                ax,ay = vertices[a]; bx,by = vertices[b]
                can_face = (bx-ax)*(y-ay)-(by-ay)*(x-ax)<0
                xmin,ymin,xmax,ymax = boxes[leaf]
                dx,dy = max(xmin-x,x-xmax,0),max(ymin-y,y-ymax,0)
                if can_face:
                    self.assertTrue(data['masks'][facing*data['mask_stride']+leaf//8] & (1<<(leaf%8)))
                    if dx*dx+dy*dy <= 1024*1024:
                        self.assertTrue(data['masks'][near*data['mask_stride']+leaf//8] & (1<<(leaf%8)))

    def test_two_original_rooms(self):
        text,r = self.compile(fixture())
        self.assertEqual(r['subsectors'],2)
        self.assertEqual(r['pvs_visible_pairs'],4)
        self.assertIn('const MapInfo',text)

    def test_segment_render_recipes(self):
        recipe = compiler.segment_render_recipe
        self.assertEqual(recipe((0,128,192),(16,128,0)), (5120,0,640,2,13))
        # Descending, ceiling changes, closed portals and solid walls stay general.
        for front, back in [((16,128,192),(0,128,0)),
                            ((0,128,192),(16,96,0)),
                            ((0,128,192),(128,128,0)),
                            ((0,128,192),None)]:
            self.assertEqual(recipe(front,back)[3],0)
        self.assertEqual(recipe((0,128,192),(0,128,0))[3],1)
        for light, shade in [(0,4),(95,4),(96,5),(159,5),(160,13),(223,13),(224,14),(255,14)]:
            self.assertEqual(recipe((-1024,0,light),(-1008,0,0)),(0,-40960,-40320,2,shade))

    def test_floor_step_fixture(self):
        entries = []
        for name, blob in fixture():
            if name == 'SECTORS':
                blob = bytearray(blob)
                struct.pack_into('<h',blob,26,16)
            entries.append((name,blob))
        text,r = self.compile(entries)
        self.assertEqual(r['compiled_floor_steps'],1)
        self.assertEqual(r['compiled_skip_segments'],0)
        self.assertEqual(r['render_recipe_bytes'],8*16)
        self.assertIn('const MapSegRender map_seg_render[]',text)
        self.assertIn('{5120,0,640,2,13}',text)

    def test_stair_packet_order_and_facing(self):
        for movers in (False,True):
            text,report = compiler.compile_wad(ROOT/'map01.wad',preview=True,open_movers=movers)
            def array(name):
                body = re.search(r'\b'+name+r'\[\] = \{\n(.*?)\n\};',text,re.S).group(1)
                return ast.literal_eval('['+body.replace('{','[').replace('}',']')+']')
            vertices,sectors,segs,leaves,nodes,packets,entries,encoded,node_packet = map(array,
                ('map_vertices','map_sectors','map_segs','map_leaves','map_nodes','map_stair_packets',
                 'map_stair_leaves','map_stair_segs','map_node_packet'))
            self.assertGreaterEqual(report['stair_packet_count'],3)
            self.assertGreaterEqual(len(report['stair_runs']),4)
            for root in report['stair_packet_roots']:
                low,high,axis,count,offsets = packets[node_packet[root]-1]
                for side,coordinate in enumerate((low-1,high+1)):
                    for transverse in (-8192,0,8192):
                        x,y = (coordinate,transverse) if axis == 0 else (transverse,coordinate)
                        order = []
                        def walk(ref):
                            if ref & 0x8000:
                                order.append(ref & 0x7fff)
                                return
                            nx,ny,dx,dy,ch = nodes[ref]
                            s = int(dx*(y-ny)-dy*(x-nx)>0)
                            walk(ch[s]); walk(ch[s^1])
                        walk(root)
                        actual = entries[offsets[side]:offsets[side]+count]
                        self.assertEqual([e[0] for e in actual],order)
                        for leaf,first,n in actual:
                            start,total,sector = leaves[leaf]
                            got = encoded[first:first+n]
                            self.assertEqual([v & 0x7fff for v in got],sorted(v & 0x7fff for v in got))
                            for v in got:
                                i = v & 0x7fff
                                self.assertTrue(start <= i < start+total)
                                if v & 0x8000:
                                    a,b,*_ = segs[i]; ax,ay = vertices[a]; bx,by = vertices[b]
                                    self.assertLess((bx-ax)*(y-ay)-(by-ay)*(x-ax),0)
                            included = {v & 0x7fff for v in got}
                            for i in range(start,start+total):
                                if i in included:
                                    continue
                                a,b,f,bk,_ = segs[i]
                                recipe = compiler.segment_render_recipe(sectors[f],sectors[bk] if bk>=0 else None)
                                if recipe[3] != 1:
                                    ax,ay = vertices[a]; bx,by = vertices[b]
                                    self.assertGreaterEqual((bx-ax)*(y-ay)-(by-ay)*(x-ax),0)

    def test_stair_block_surfaces(self):
        for movers in (False, True):
            text, report = compiler.compile_wad(ROOT/'map01.wad', preview=True, open_movers=movers)
            def array(name):
                body = re.search(r'\b'+name+r'\[\] = \{\n(.*?)\n\};', text, re.S).group(1)
                return ast.literal_eval('['+body.replace('{','[').replace('}',']')+']')
            blocks, surfaces, vertices, packets, entries, encoded, segs, sectors = map(array,
                ('map_stair_blocks','map_stair_surfaces','map_stair_vertices','map_stair_packets',
                 'map_stair_leaves','map_stair_segs','map_segs','map_sectors'))
            self.assertEqual(report['stair_block_count'], report['stair_packet_count'])
            for block, packet in zip(blocks, packets):
                fv, nv, firsts, counts = block
                self.assertTrue(0 < nv <= 64)
                local = vertices[fv:fv+nv]
                self.assertEqual(len(local), len(set(local)))
                for side in (0, 1):
                    expected = [(leaf, value) for leaf, first, n in
                                entries[packet[4][side]:packet[4][side]+packet[3]]
                                for value in encoded[first:first+n]]
                    actual = surfaces[firsts[side]:firsts[side]+counts[side]]
                    self.assertEqual(len(actual), len(expected))
                    for surface, (leaf, value) in zip(actual, expected):
                        ceiling, floor, upper, lower, a, b, got_leaf, seg, flags, shade = surface
                        va, vb, f, bk, _ = segs[value & 0x7fff]
                        ff, fc, light = sectors[f]
                        self.assertEqual((local[a],local[b],got_leaf,seg), (va,vb,leaf,value & 0x7fff))
                        self.assertEqual((ceiling,floor), (fc*40,ff*40))
                        self.assertEqual(shade, 4 if light<96 else 5 if light<160 else 13 if light<224 else 14)
                        want = 8 if value & 0x8000 else 0
                        if bk < 0:
                            want |= 1
                        else:
                            bf, bc, _ = sectors[bk]
                            if bf>=fc or bc<=ff or bf>=bc: want |= 1
                            if bc<fc:
                                want |= 2
                                self.assertEqual(upper, bc*40)
                            if bf>ff:
                                want |= 4
                                self.assertEqual(lower, bf*40)
                            if fc==bc and ff<bf<fc: want |= 16
                        self.assertEqual(flags, want)

    def test_stair_block_limits_fall_back(self):
        # An oversized packet remains valid geometry; it gets no block executor.
        segs = [(2*i,2*i+1,0,-1,0) for i in range(65)]
        blocks,surfaces,vertices = compiler.compile_stair_blocks(
            [(0,128,192)],segs,[(0,1,0,1,[0,1])],
            [(0,0,65),(0,65,65)],list(range(65))*2)
        self.assertEqual(blocks, [(0,0,[0,0],[0,0])])
        self.assertEqual((surfaces,vertices), ([],[]))

    def test_real_wad(self):
        _,r = compiler.compile_wad(ROOT/'map01.wad',preview=True)
        self.assertEqual((r['sectors'],r['subsectors'],r['bsp_depth']),(82,204,17))

    def test_open_movers_real_wad(self):
        text,r = compiler.compile_wad(ROOT/'map01.wad',preview=True,open_movers=True)
        changes = {c['sector']: c for c in r['mover_changes']}
        self.assertEqual(set(changes), {3,12,28,41,19,29})
        for sector in (3,12,28,41):
            c = changes[sector]
            self.assertEqual(c['kind'], 'door')
            self.assertGreaterEqual(c['after'][1]-c['after'][0],48)
        self.assertEqual(changes[19]['after'], [-48,176])
        self.assertEqual(changes[29]['after'], [-48,176])
        self.assertIn('const uint16_t map_open_movers = 1;',text)
        # Geometry/collision agree: only two-sided mover boundaries lose blocking,
        # and only lift/floor boundaries acquire the step-height bypass.
        records = text.split('const MapCollision map_collision[] = {\n',1)[1].split('};',1)[0]
        for row in records.strip().splitlines():
            x,y,dx,dy,front,back,flags = map(int,row.strip().strip(',{}').split(','))
            if back < 0:
                self.assertFalse(flags & 0x8000)
            elif front in changes or back in changes:
                self.assertFalse(flags & 1)
                self.assertEqual(bool(flags & 0x8000), front in (19,29) or back in (19,29))
        _,legacy = compiler.compile_wad(ROOT/'map01.wad',preview=True)
        self.assertFalse(legacy['open_movers'])
        self.assertEqual(legacy['mover_changes'],[])

    def test_open_movers_requires_preview(self):
        with self.assertRaises(compiler.MapError):
            self.compile(fixture(),open_movers=True)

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
