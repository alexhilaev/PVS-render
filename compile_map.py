#!/usr/bin/env python3
"""Classic Doom geometry -> native ROM arrays and conservative sector PVS.
No textures, executable input, REJECT-based culling, or gameplay import.
"""
import argparse
import json
import struct
import math
from pathlib import Path
import importlib.util
_spec = importlib.util.spec_from_file_location('render_lists', Path(__file__).with_name('render_lists.py'))
_render_lists = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_render_lists)
compile_render_lists = _render_lists.compile_render_lists
_spec_vis = importlib.util.spec_from_file_location('offline_visibility', Path(__file__).with_name('offline_visibility.py'))
_vis = importlib.util.module_from_spec(_spec_vis)
_spec_vis.loader.exec_module(_vis)
_spec_lod = importlib.util.spec_from_file_location('precompiled_lod', Path(__file__).with_name('precompiled_lod.py'))
_lod = importlib.util.module_from_spec(_spec_lod)
_spec_lod.loader.exec_module(_lod)


class MapError(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise MapError(message)


def segment_render_recipe(front, back):
    """Exact static classification, after any offline mover changes.

    Floor-step specialization needs an open portal and identical ceilings.
    It does not infer occlusion, merge BSP edges, or remove individual risers.
    Keep enum values synchronized with map_format.h.
    """
    floor, ceiling, light = front
    shade = 4 if light < 96 else 5 if light < 160 else 13 if light < 224 else 14
    kind = 0
    if back is not None:
        bf, bc, _ = back
        if floor == bf and ceiling == bc:
            kind = 1
        elif ceiling == bc and floor < bf < ceiling:
            kind = 2
    return (ceiling * 40, floor * 40, back[0] * 40 if back else 0, kind, shade)


def compile_stair_packets(vertices, sectors, segs, leaves, nodes, node_bounds, root):
    """Compile straight stair runs and exact BSP orders for exterior views.

    A packet replaces only a complete, parallel-partition BSP subtree. Its
    entry limits enclose every partition and endpoint, so both leaf order and
    axial-edge facing can be proved offline. Side/inside views use the BSP.
    """
    pairs = {}
    for i, (a,b,f,bk,flags) in enumerate(segs):
        if segment_render_recipe(sectors[f], sectors[bk] if bk >= 0 else None)[3] != 2:
            continue
        pairs.setdefault((f,bk), []).append(i)
    signatures = {}
    for (f,bk), ids in pairs.items():
        points = [vertices[v] for i in ids for v in segs[i][:2]]
        for axis in (0,1):
            if len({p[axis] for p in points}) != 1:
                continue
            intervals = sorted((min(vertices[segs[i][0]][1-axis],vertices[segs[i][1]][1-axis]),
                                max(vertices[segs[i][0]][1-axis],vertices[segs[i][1]][1-axis])) for i in ids)
            end = intervals[0][1]
            for lo,hi in intervals[1:]:
                if lo > end:
                    break
                end = max(end,hi)
            else:
                key = (axis,sectors[f][1],intervals[0][0],end)
                signatures.setdefault(key, []).append((f,bk,points[0][axis]))
    runs = []
    for signature, edges in signatures.items():
        adjacent = {}
        for f,bk,plane in edges:
            adjacent.setdefault(f,set()).add(bk)
            adjacent.setdefault(bk,set()).add(f)
        pending = set(adjacent)
        while pending:
            component = set()
            todo = [min(pending)]
            while todo:
                s = todo.pop()
                if s in component:
                    continue
                component.add(s)
                todo.extend(adjacent[s]-component)
            pending -= component
            chain = sorted(component,key=lambda s: sectors[s][0])
            chain_edges = [(f,b,p) for f,b,p in edges if f in component]
            if len(chain) < 3 or len(chain_edges) != len(chain)-1:
                continue
            by_pair = {(f,b): p for f,b,p in chain_edges}
            if any((a,b) not in by_pair for a,b in zip(chain,chain[1:])):
                continue
            planes = [by_pair[a,b] for a,b in zip(chain,chain[1:])]
            if not (all(a < b for a,b in zip(planes,planes[1:])) or
                    all(a > b for a,b in zip(planes,planes[1:]))):
                continue
            runs.append(dict(axis=signature[0],sectors=chain,planes=planes))

    summaries = {}
    def summarize(ref):
        if ref & 0x8000:
            return ([ref & 0x7fff],set(),[])
        x,y,dx,dy,children = nodes[ref]
        a,aa,ap = summarize(children[0]); b,ba,bp = summarize(children[1])
        axis = 0 if dx == 0 else 1 if dy == 0 else 2
        result = (a+b,aa|ba|{axis},ap+bp+[x if axis == 0 else y])
        summaries[ref] = result
        return result
    summarize(root)
    packets, packet_leaves, packet_segs = [], [], []
    node_packet = [0]*len(nodes)
    packet_roots = []
    def emit(ref):
        if ref & 0x8000:
            return
        ids,axes,planes = summaries[ref]
        sector_set = {leaves[i][2] for i in ids}
        eligible = [r for r in runs if axes == {r['axis']} and len(set(r['sectors']) & sector_set) >= 3]
        if not eligible or not 3 <= len(ids) <= 32:
            for child in nodes[ref][4]:
                emit(child)
            return
        axis = eligible[0]['axis']
        box = node_bounds[ref]
        low = min(box[axis],min(planes)); high = max(box[axis+2],max(planes))
        offsets = []
        for coordinate in (low-1,high+1):
            order = []
            def ordered(q):
                if q & 0x8000:
                    order.append(q & 0x7fff)
                    return
                x,y,dx,dy,ch = nodes[q]
                cross = -dy*(coordinate-x) if axis == 0 else dx*(coordinate-y)
                side = int(cross > 0)
                ordered(ch[side]); ordered(ch[side^1])
            ordered(ref)
            offsets.append(len(packet_leaves))
            for leaf in order:
                first,count,sector = leaves[leaf]
                start = len(packet_segs)
                for i in range(first,first+count):
                    a,b,f,bk,flags = segs[i]
                    if segment_render_recipe(sectors[f], sectors[bk] if bk >= 0 else None)[3] == 1:
                        continue
                    v,w = vertices[a],vertices[b]
                    proven = v[axis] == w[axis]
                    if proven:
                        cross = (-(w[1]-v[1])*(coordinate-v[0]) if axis == 0 else
                                 (w[0]-v[0])*(coordinate-v[1]))
                        if cross >= 0:
                            continue
                    packet_segs.append(i | (0x8000 if proven else 0))
                packet_leaves.append((leaf,start,len(packet_segs)-start))
        node_packet[ref] = len(packets)+1
        packets.append((low,high,axis,len(ids),offsets))
        packet_roots.append(ref)
    emit(root)
    require(len(packet_leaves) < 65536 and len(packet_segs) < 65536, 'stair packets exceed format')
    return packets,packet_leaves,packet_segs,node_packet,runs,packet_roots


def compile_stair_blocks(sectors, segs, packets, packet_leaves, packet_segs):
    """One executable block per complete packet, with two proved surface orders.

    Keep side walls and exits in the block: batching only the rising boundaries
    would incorrectly move them across other surfaces. No runtime sector walk.
    Bounds are implementation limits, not reasons to reject an otherwise valid map.
    """
    blocks, surfaces, vertices = [], [], []
    for low, high, axis, count, offsets in packets:
        orders = [[(leaf, encoded) for leaf, first, n in packet_leaves[o:o+count]
                   for encoded in packet_segs[first:first+n]] for o in offsets]
        ids = sorted({v for order in orders for _, enc in order for v in segs[enc & 0x7fff][:2]})
        if len(ids) > 64 or any(len(order) > 64 for order in orders):
            blocks.append((0, 0, [0, 0], [0, 0]))
            continue
        local = {v: i for i, v in enumerate(ids)}
        first_vertex = len(vertices)
        vertices.extend(ids)
        firsts = []
        for order in orders:
            firsts.append(len(surfaces))
            for leaf, encoded in order:
                seg = encoded & 0x7fff
                a, b, f, bk, _ = segs[seg]
                floor, ceiling, light = sectors[f]
                flags = 8 if encoded & 0x8000 else 0
                upper = lower = 0
                if bk < 0:
                    flags |= 1
                else:
                    bf, bc, _ = sectors[bk]
                    if bf >= ceiling or bc <= floor or bf >= bc:
                        flags |= 1
                    if bc < ceiling:
                        flags |= 2
                        upper = bc * 40
                    if bf > floor:
                        flags |= 4
                        lower = bf * 40
                    if segment_render_recipe(sectors[f], sectors[bk])[3] == 2:
                        flags |= 16
                shade = 4 if light < 96 else 5 if light < 160 else 13 if light < 224 else 14
                surfaces.append((ceiling*40, floor*40, upper, lower,
                                 local[a], local[b], leaf, seg, flags, shade))
        blocks.append((first_vertex, len(ids), firsts, [len(o) for o in orders]))
    require(len(vertices) < 65536 and len(surfaces) < 65536, 'stair blocks exceed format')
    return blocks, surfaces, vertices


def compile_wad(path, marker='MAP01', preview=False, all_visible=False, open_movers=False, render_distance=1024, precompiled_lod=0, offline_occlusion=False):
    require(0 <= render_distance <= 16384, 'invalid render-list distance')
    data = Path(path).read_bytes()
    require(12 <= len(data) <= 64 * 1024 * 1024, 'invalid WAD size')
    magic, count, directory = struct.unpack_from('<4sII', data)
    require(magic in (b'IWAD', b'PWAD'), 'not a WAD')
    require(count <= 100000 and directory >= 12 and directory + count * 16 <= len(data), 'invalid directory')
    entries = []
    for i in range(count):
        pos, size, name = struct.unpack_from('<II8s', data, directory + 16 * i)
        require(pos <= len(data) and size <= len(data) - pos, 'lump outside file')
        entries.append((name.rstrip(b'\0').decode('ascii', errors='replace'), data[pos:pos+size]))
    starts = [i for i, e in enumerate(entries) if e[0] == marker.upper()]
    require(len(starts) == 1, 'map marker missing or ambiguous')
    start = starts[0] + 1
    block = []
    for name, blob in entries[start:]:
        if name.startswith('MAP') or (len(name) == 4 and name[0] == 'E' and name[2] == 'M'):
            break
        block.append((name, blob))
    names = [n for n, _ in block]
    require('TEXTMAP' not in names and 'BEHAVIOR' not in names, 'UDMF/Hexen maps are unsupported')
    lumps = dict(block)
    def rows(name, fmt):
        require(names.count(name) == 1, 'missing/duplicate ' + name)
        blob = lumps[name]
        require(len(blob) % struct.calcsize(fmt) == 0, 'invalid record length: ' + name)
        return list(struct.iter_unpack(fmt, blob))
    vertices = rows('VERTEXES', '<hh')
    sectors0 = rows('SECTORS', '<hh8s8shhh')
    sides = rows('SIDEDEFS', '<hh8s8s8sH')
    lines = rows('LINEDEFS', '<7H')
    segs0 = rows('SEGS', '<6H')
    leaves0 = rows('SSECTORS', '<2H')
    nodes0 = rows('NODES', '<12h2H')
    things = rows('THINGS', '<5h')
    for name, seq in [('vertices', vertices), ('sectors', sectors0), ('lines', lines), ('segs', segs0), ('leaves', leaves0)]:
        require(0 < len(seq) < 32768, name + ' count outside format')
    require(len(nodes0) < 32768, 'too many BSP nodes')
    require(all(abs(x) <= 8192 and abs(y) <= 8192 for x, y in vertices), 'coordinates exceed safe arithmetic range +/-8192')
    require(max(x for x,y in vertices)-min(x for x,y in vertices) <= 8192 and max(y for x,y in vertices)-min(y for x,y in vertices) <= 8192, 'map span exceeds 8192')
    sectors = []
    for floor, ceil, ft, ct, light, special, tag in sectors0:
        require(-1024 <= floor <= ceil <= 1024 and ceil-floor <= 1024, 'unsupported height range')
        require(0 <= light <= 255, 'invalid sector light')
        sectors.append((floor, ceil, light))
    require(max(s[1] for s in sectors)-min(s[0] for s in sectors) <= 1024, 'total height range exceeds 1024')
    for s in sides:
        require(s[5] < len(sectors), 'invalid sidedef sector')
    collision = []
    portals = [[] for _ in sectors]
    points = [[] for _ in sectors]
    masked = 0
    for a,b,flags,special,tag,right,left in lines:
        require(a < len(vertices) and b < len(vertices) and a != b, 'invalid linedef vertices')
        require(right < len(sides) and (left == 65535 or left < len(sides)), 'invalid linedef sides')
        require(bool(flags & 4) == (left != 65535), 'two-sided flag/sidedef mismatch')
        front = sides[right][5]
        back = -1 if left == 65535 else sides[left][5]
        x,y = vertices[a]; u,v = vertices[b]
        require((x,y) != (u,v), 'zero-length line')
        collision.append((x,y,u-x,v-y,front,back,flags & 0x7fff))
        points[front] += [(x,y),(u,v)]
        if back >= 0:
            points[back] += [(x,y),(u,v)]
            masked += sum(sides[k][4].rstrip(b'\0') not in (b'', b'-') for k in (right,left))
            # Do not use height closure as a PVS authority. Doom's rounded
            # split vertices and finite raster precision can expose an edge
            # sample beyond a closed portal. Runtime still draws it closed.
            portals[front].append((back,x,y,u-x,v-y))
            portals[back].append((front,u,v,x-u,y-v))
    mover_changes = []
    if open_movers:
        require(preview, '--open-movers requires --static-preview')
        # Explicit classic-Doom actions used by the supplied map. Other actions
        # remain reported/ignored, never inferred from arbitrary sector tags.
        doors, lifts = set(), set()
        for a,b,flags,special,tag,right,left in lines:
            if special == 1 and left != 65535:
                doors.add(sides[left][5])
            if special in (36, 88) and tag:
                lifts.update(i for i,sector in enumerate(sectors0) if sector[6] == tag)
        original = list(sectors)
        neighbors = [set() for _ in sectors]
        for x,y,dx,dy,front,back,flags in collision:
            if back >= 0 and front != back:
                neighbors[front].add(back); neighbors[back].add(front)
        for i in sorted(doors | lifts):
            adjacent = [original[j] for j in neighbors[i]]
            require(adjacent, 'mover sector has no neighboring sector')
            floor,ceil,light = original[i]
            if i in lifts:
                floor = min([floor] + [s[0] for s in adjacent])
            if i in doors:
                floor = min(s[0] for s in adjacent)
                ceil = min(s[1] for s in adjacent)
            require(ceil-floor >= 48, 'cannot make mover passable safely')
            sectors[i] = (floor,ceil,light)
            mover_changes.append(dict(sector=i,kind='door' if i in doors else 'lift',
                                      before=list(original[i][:2]),after=[floor,ceil]))
        # Preserve one-sided walls. On lift boundaries bypass only the step-up
        # limit so a static lowered lift does not trap the player at its bottom.
        collision = [(x,y,dx,dy,f,b,((flags & ~1) | (0x8000 if f in lifts or b in lifts else 0))
                      if b >= 0 and (f in doors|lifts or b in doors|lifts) else flags)
                     for x,y,dx,dy,f,b,flags in collision]
    segs = []
    for a,b,angle,line,direction,offset in segs0:
        require(a < len(vertices) and b < len(vertices) and line < len(lines) and direction in (0,1), 'invalid seg reference')
        ld = lines[line]
        side = ld[5+direction]; other = ld[6-direction]
        require(side != 65535 and side < len(sides), 'seg faces missing side')
        front = sides[side][5]
        back = -1 if other == 65535 else sides[other][5]
        segs.append((a,b,front,back,ld[2]))
    seg_render = [segment_render_recipe(sectors[f], sectors[b] if b >= 0 else None)
                  for a,v,f,b,flags in segs]
    leaves = []
    used_segs = set()
    for n,first in leaves0:
        require(n > 0 and first+n <= len(segs), 'invalid subsector range')
        ids = set(range(first,first+n))
        require(not (ids & used_segs), 'overlapping subsector seg ranges')
        used_segs |= ids
        sector = segs[first][2]
        require(all(s[2] == sector for s in segs[first:first+n]), 'mixed sectors in subsector')
        leaves.append((first,n,sector))
    require(len(used_segs) == len(segs), 'unreferenced segs')
    nodes = []
    for n in nodes0:
        x,y,dx,dy = n[:4]
        require((dx or dy) and max(abs(x),abs(y),abs(dx),abs(dy)) <= 16384, 'invalid/oversized BSP partition')
        nodes.append((x,y,dx,dy,n[-2:]))
    root = len(nodes)-1 if nodes else 0x8000
    seen_nodes, seen_leaves = set(), set()
    max_depth = 0
    def visit(ref, depth, ancestors):
        nonlocal max_depth
        require(depth <= 60, 'BSP too deep/cyclic')
        max_depth = max(max_depth,depth)
        if ref & 0x8000:
            leaf = ref & 0x7fff
            require(leaf < len(leaves) and leaf not in seen_leaves, 'invalid/repeated BSP leaf')
            seen_leaves.add(leaf)
            first,n,_ = leaves[leaf]
            for a,b,*_ in segs[first:first+n]:
                for vertex in (a,b):
                    px,py = vertices[vertex]
                    for x,y,dx,dy,side in ancestors:
                        cross = dx*(py-y)-dy*(px-x)
                        tolerance = 4*(abs(dx)+abs(dy))
                        require(cross <= tolerance if side == 0 else cross >= -tolerance, 'BSP geometry crosses ancestor partition')
            return
        require(ref < len(nodes) and ref not in seen_nodes, 'invalid/repeated BSP node')
        seen_nodes.add(ref)
        x,y,dx,dy,children = nodes[ref]
        for side,child in enumerate(children):
            visit(child,depth+1,ancestors+[(x,y,dx,dy,side)])
    visit(root,0,[])
    require(len(seen_nodes) == len(nodes) and len(seen_leaves) == len(leaves), 'unreachable BSP data')
    starts = [t for t in things if t[3] == 1]
    require(len(starts) == 1, 'need exactly one player-one start')
    sx,sy,angle,_,_ = starts[0]
    require(-8192 <= sx <= 8192 and -8192 <= sy <= 8192, 'spawn outside range')
    ref = root
    while not ref & 0x8000:
        x,y,dx,dy,ch = nodes[ref]
        ref = ch[int(dx*(sy-y)-dy*(sx-x) > 0)]
    spawn_sector = leaves[ref & 0x7fff][2]
    require(sectors[spawn_sector][1]-sectors[spawn_sector][0] >= 48, 'spawn has insufficient headroom')
    # A BSP leaf extends infinitely outside the map. Test its seg halfplanes too.
    first,n,_ = leaves[ref & 0x7fff]
    for a,b,*_ in segs[first:first+n]:
        x,y = vertices[a]; u,v = vertices[b]
        require((u-x)*(sy-y)-(v-y)*(sx-x) <= 4*(abs(u-x)+abs(v-y)), 'spawn outside leaf boundary')
    warnings = []
    specials = sum(bool(l[3] or l[4]) for l in lines)
    sector_specials = sum(bool(s[5] or s[6]) for s in sectors0)
    actors = sum(t[3] != 1 for t in things)
    if specials or sector_specials or actors or masked:
        require(preview, 'gameplay/masked features present; pass --static-preview to explicitly ignore')
        warnings.append(f'STATIC PREVIEW: ignored {specials} special/tagged lines, {sector_specials} special/tagged sectors, {actors} other things and {masked} two-sided middle textures; no gameplay simulation')
    warnings.append(f'{sum(s[0] == s[1] for s in sectors)} zero-height sectors remain CLOSED; doors/lifts are not animated')
    if open_movers:
        warnings.append(f'STATIC BYPASS: opened/lowered {len(mover_changes)} mover sectors; lift boundary step limits bypassed; no animation')
    stride = (len(sectors)+7)//8
    pvs = bytearray(stride*len(sectors))
    for source in range(len(sectors)):
        require(points[source], 'sector has no boundary')
        xs = [p[0] for p in points[source]]; ys = [p[1] for p in points[source]]
        corners = [(x,y) for x in (min(xs)-4,max(xs)+4) for y in (min(ys)-4,max(ys)+4)]
        seen = {source}; pending = [source]
        if all_visible:
            seen = set(range(len(sectors))); pending = []
        while pending:
            current = pending.pop()
            for dest,x,y,dx,dy in portals[current]:
                # A straight sightline must cross every outgoing portal from its
                # front/right side. Source AABB deliberately over-approximates.
                if dest not in seen and min(dx*(py-y)-dy*(px-x) for px,py in corners) <= 4*(abs(dx)+abs(dy)):
                    seen.add(dest); pending.append(dest)
        for target in seen:
            pvs[source*stride+target//8] |= 1 << (target%8)
    node_bounds = [None] * len(nodes)
    leaf_bounds = []
    for first,n,_ in leaves:
        pts = [vertices[v] for a,b,*_ in segs[first:first+n] for v in (a,b)]
        # Pad rounded BSP split vertices; never trust source NODES bounding boxes.
        leaf_bounds.append((min(p[0] for p in pts)-4,min(p[1] for p in pts)-4,
                            max(p[0] for p in pts)+4,max(p[1] for p in pts)+4))
    def bounds(ref):
        if ref & 0x8000:
            return leaf_bounds[ref & 0x7fff]
        a,b = (bounds(ch) for ch in nodes[ref][4])
        result = (min(a[0],b[0]),min(a[1],b[1]),max(a[2],b[2]),max(a[3],b[3]))
        node_bounds[ref] = result
        return result
    bounds(root)
    stair_packets,stair_leaves,stair_segs,node_packet,stair_runs,stair_roots = compile_stair_packets(
        vertices,sectors,segs,leaves,nodes,node_bounds,root)
    stair_blocks,stair_surfaces,stair_vertices = compile_stair_blocks(
        sectors,segs,stair_packets,stair_leaves,stair_segs)
    lod = _lod.compile_lod(vertices,sectors,segs,leaves,stair_runs,precompiled_lod)
    visibility = _vis.VisibilityCompiler(vertices,sectors,segs,leaves,collision,render_distance,offline_occlusion)
    render_lists = compile_render_lists(nodes,leaves,root,vertices,segs,sectors,leaf_bounds,render_distance,visibility)
    rotation_points = list(vertices)
    point_ids = {p:i for i,p in enumerate(rotation_points)}
    def with_corners(box):
        x,y,u,v = box
        ids = []
        for p in ((x,y),(x,v),(u,y),(u,v)):
            if p not in point_ids:
                point_ids[p] = len(rotation_points)
                rotation_points.append(p)
            ids.append(point_ids[p])
        return (*box,ids)
    node_bounds = [with_corners(b) for b in node_bounds]
    leaf_bounds = [with_corners(b) for b in leaf_bounds]
    rotation_bytes = len(rotation_points)*256*8
    require(rotation_bytes <= 3500000, 'rotation ROM exceeds 3.5 MB budget')
    info = (len(vertices),len(sectors),len(segs),len(leaves),len(nodes),len(lines),stride,root,max_depth,sx,sy,round(angle*1024/360)%1024,spawn_sector)
    arrays = [('MapVertex','map_vertices',vertices),('MapSector','map_sectors',sectors),('MapSeg','map_segs',segs),('MapSegRender','map_seg_render',seg_render),('MapStairBlock','map_stair_blocks',stair_blocks),('MapStairSurface','map_stair_surfaces',stair_surfaces),('uint16_t','map_stair_vertices',stair_vertices),('MapStairPacket','map_stair_packets',stair_packets),('MapStairLeaf','map_stair_leaves',stair_leaves),('uint16_t','map_stair_segs',stair_segs),('uint16_t','map_node_packet',node_packet),('MapLeaf','map_leaves',leaves),('MapNode','map_nodes',nodes),('MapBounds','map_node_bounds',node_bounds),('MapBounds','map_leaf_bounds',leaf_bounds),('MapCollision','map_collision',collision),('uint8_t','map_pvs',list(pvs))]
    lod_recipes = [segment_render_recipe(lod['sectors'][f], lod['sectors'][b] if b >= 0 else None)
                   for a,v,f,b,*_ in segs] if precompiled_lod else []
    arrays += [('MapSector','map_lod_sectors',lod['sectors']),
               ('MapSegRender','map_lod_render',lod_recipes),
               ('MapLodBounds','map_lod_bounds',lod['boxes']),
               ('uint16_t','map_lod_leaf_group',lod['leaf_group']),
               ('MapRenderRange','map_lod_ranges',lod['ranges']),
               ('uint16_t','map_lod_segs',lod['segs']),
               ('uint8_t','map_lod_flags',lod['flags'])]
    arrays += [('MapRenderLocate','map_render_locator',render_lists['locator']),
               ('MapRenderMasks','map_render_region_masks',render_lists['region_masks']),
               ('uint8_t','map_render_masks',render_lists['masks']),
               ('MapRenderRange','map_render_regions',render_lists['regions']),
               ('uint16_t','map_render_region_chunks',render_lists['region_chunks']),
               ('MapRenderRange','map_render_chunks',render_lists['chunks']),
               ('uint16_t','map_render_chunk_leaves',render_lists['chunk_leaves'])]
    def init(v):
        return '{'+','.join(init(x) for x in v)+'}' if isinstance(v,(tuple,list)) else str(v)
    text = ''
    text += '/* Generated by compile_map.py; static geometry, no imported art. */\n#include "map_format.h"\n'
    for typ,name,values in arrays:
        text += f'const {typ} {name}[] = {{\n'
        # A dummy node keeps ISO C valid for a one-leaf map.
        if not values:
            text += ' 0,\n' if typ.startswith('uint') else ' {0},\n'
        else:
            text += ''.join(' '+init(v)+',\n' for v in values)
        text += '};\n'
    text += 'const uint16_t map_lod_group_count = '+str(len(lod['boxes']))+';\n'
    text += 'const uint16_t map_precompiled_lod = '+str(precompiled_lod)+';\n'
    text += 'const uint16_t map_render_distance = '+str(render_distance)+';\n'
    text += 'const uint16_t map_render_mask_stride = '+str(render_lists['mask_stride'])+';\n'
    text += 'const uint32_t map_render_root = '+str(render_lists['root'])+'u;\n'
    text += 'const uint16_t map_open_movers = '+str(int(open_movers))+';\n'
    text += 'const uint16_t map_rotation_stride = '+str(len(rotation_points))+';\n'
    text += 'const MapRotation map_rotations[] = {\n'
    for rotation_angle in range(256):
        cs = round(math.cos(rotation_angle*2*math.pi/1024)*16384)
        sn = round(math.sin(rotation_angle*2*math.pi/1024)*16384)
        text += ''.join(' {'+str(x*cs+y*sn)+','+str(y*cs-x*sn)+'},\n' for x,y in rotation_points)
    text += '};\n'
    text += 'const MapInfo map_info = '+init(info)+';\n'
    size = len(vertices)*4+len(sectors)*6+len(segs)*10+len(leaves)*6+max(1,len(nodes))*12+len(lines)*14+len(pvs)+26+(max(1,len(nodes))+len(leaves))*16+rotation_bytes+4
    recipe_bytes = len(seg_render)*16
    packet_bytes = max(1,len(stair_packets))*12+max(1,len(stair_leaves))*6+max(1,len(stair_segs))*2+max(1,len(node_packet))*2
    block_bytes = max(1,len(stair_blocks))*12+max(1,len(stair_surfaces))*28+max(1,len(stair_vertices))*2
    size += recipe_bytes+packet_bytes+block_bytes+render_lists['bytes']
    report = dict(stair_block_bytes=block_bytes,stair_block_count=sum(bool(b[1]) for b in stair_blocks),stair_block_max_surfaces=max((max(b[3]) for b in stair_blocks),default=0),stair_block_max_vertices=max((b[1] for b in stair_blocks),default=0),stair_runs=stair_runs,stair_packet_roots=stair_roots,stair_packet_bytes=packet_bytes,stair_packet_count=len(stair_packets),render_recipe_bytes=recipe_bytes,compiled_floor_steps=sum(r[3] == 2 for r in seg_render),compiled_skip_segments=sum(r[3] == 1 for r in seg_render),vertices=len(vertices),sectors=len(sectors),segs=len(segs),subsectors=len(leaves),bsp_nodes=len(nodes),bsp_depth=max_depth,linedefs=len(lines),rom_map_bytes=size,rotation_bytes=rotation_bytes,rotation_points=len(rotation_points),pvs_bytes=len(pvs),pvs_visible_pairs=sum(v.bit_count() for v in pvs),pvs_possible_pairs=len(sectors)**2,spawn=[sx,sy,angle,spawn_sector],warnings=warnings,open_movers=open_movers,mover_changes=mover_changes)
    lod_bytes = (max(1,len(lod['boxes']))*8 + max(1,len(lod['leaf_group']))*2 +
                 max(1,len(lod['ranges']))*6 + max(1,len(lod['segs']))*2 +
                 max(1,len(lod['flags'])) + max(1,len(lod['sectors']))*6 +
                 max(1,len(lod_recipes))*16 + 4)
    size += lod_bytes
    report['rom_map_bytes'] = size
    report.update(precompiled_lod=precompiled_lod,lod_bytes=lod_bytes,lod_groups=lod['groups'],lod_proxies=lod['proxies'],lod_omitted_segments=lod['omitted'],lod_window_segments=lod['windows'])
    report.update(offline_occlusion=int(offline_occlusion))
    report.update(offline_visibility=visibility.stats)
    report.update(render_list_bytes=render_lists['bytes'],render_list_regions=len(render_lists['regions']),render_list_locator_nodes=len(render_lists['locator']),render_list_locator_depth=render_lists['depth'],render_list_chunks=len(render_lists['chunks']),render_list_masks=len(render_lists['masks'])//render_lists['mask_stride'],render_list_chunk_width=render_lists['chunk_width'],render_list_distance=render_distance)
    return text,report


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--wad',required=True); ap.add_argument('--map',default='MAP01')
    ap.add_argument('--output',required=True); ap.add_argument('--report')
    ap.add_argument('--static-preview',action='store_true')
    ap.add_argument('--pvs-all-visible',action='store_true')
    ap.add_argument('--render-distance',type=int,default=1024)
    ap.add_argument('--precompiled-lod',type=int,default=0)
    ap.add_argument('--offline-occlusion',type=int,choices=(0,1),default=0)
    ap.add_argument('--open-movers',action='store_true',help='temporary static bypass for type-1 doors and tagged type-36/88 lifts/floors')
    args = ap.parse_args()
    try:
        text,report = compile_wad(args.wad,args.map,args.static_preview,args.pvs_all_visible,args.open_movers,args.render_distance,args.precompiled_lod,bool(args.offline_occlusion))
        Path(args.output).write_text(text)
        if args.report:
            Path(args.report).write_text(json.dumps(report,indent=2)+'\n')
        print(json.dumps(report,indent=2))
    except (MapError,ValueError,OSError,struct.error) as e:
        ap.exit(1,'map compiler: '+str(e)+'\n')


if __name__ == '__main__':
    main()
