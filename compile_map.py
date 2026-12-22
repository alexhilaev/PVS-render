#!/usr/bin/env python3
"""Classic Doom geometry -> native ROM arrays and conservative sector PVS.
No textures, executable input, REJECT-based culling, or gameplay import.
"""
import argparse
import json
import struct
import math
from pathlib import Path


class MapError(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise MapError(message)


def compile_wad(path, marker='MAP01', preview=False, all_visible=False):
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
        collision.append((x,y,u-x,v-y,front,back,flags))
        points[front] += [(x,y),(u,v)]
        if back >= 0:
            points[back] += [(x,y),(u,v)]
            masked += sum(sides[k][4].rstrip(b'\0') not in (b'', b'-') for k in (right,left))
            # Do not use height closure as a PVS authority. Doom's rounded
            # split vertices and finite raster precision can expose an edge
            # sample beyond a closed portal. Runtime still draws it closed.
            portals[front].append((back,x,y,u-x,v-y))
            portals[back].append((front,u,v,x-u,y-v))
    segs = []
    for a,b,angle,line,direction,offset in segs0:
        require(a < len(vertices) and b < len(vertices) and line < len(lines) and direction in (0,1), 'invalid seg reference')
        ld = lines[line]
        side = ld[5+direction]; other = ld[6-direction]
        require(side != 65535 and side < len(sides), 'seg faces missing side')
        front = sides[side][5]
        back = -1 if other == 65535 else sides[other][5]
        segs.append((a,b,front,back,ld[2]))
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
    arrays = [('MapVertex','map_vertices',vertices),('MapSector','map_sectors',sectors),('MapSeg','map_segs',segs),('MapLeaf','map_leaves',leaves),('MapNode','map_nodes',nodes),('MapBounds','map_node_bounds',node_bounds),('MapBounds','map_leaf_bounds',leaf_bounds),('MapCollision','map_collision',collision),('uint8_t','map_pvs',list(pvs))]
    def init(v):
        return '{'+','.join(init(x) for x in v)+'}' if isinstance(v,(tuple,list)) else str(v)
    text = '/* Generated by compile_map.py; static geometry, no imported art. */\n#include "map_format.h"\n'
    for typ,name,values in arrays:
        text += f'const {typ} {name}[] = {{\n'
        # A dummy node keeps ISO C valid for a one-leaf map.
        if not values:
            text += ' {0},\n'
        else:
            text += ''.join(' '+init(v)+',\n' for v in values)
        text += '};\n'
    text += 'const uint16_t map_rotation_stride = '+str(len(rotation_points))+';\n'
    text += 'const MapRotation map_rotations[] = {\n'
    for rotation_angle in range(256):
        cs = round(math.cos(rotation_angle*2*math.pi/1024)*16384)
        sn = round(math.sin(rotation_angle*2*math.pi/1024)*16384)
        text += ''.join(' {'+str(x*cs+y*sn)+','+str(y*cs-x*sn)+'},\n' for x,y in rotation_points)
    text += '};\n'
    text += 'const MapInfo map_info = '+init(info)+';\n'
    size = len(vertices)*4+len(sectors)*6+len(segs)*10+len(leaves)*6+max(1,len(nodes))*12+len(lines)*14+len(pvs)+26+(max(1,len(nodes))+len(leaves))*16+rotation_bytes+2
    report = dict(vertices=len(vertices),sectors=len(sectors),segs=len(segs),subsectors=len(leaves),bsp_nodes=len(nodes),bsp_depth=max_depth,linedefs=len(lines),rom_map_bytes=size,rotation_bytes=rotation_bytes,rotation_points=len(rotation_points),pvs_bytes=len(pvs),pvs_visible_pairs=sum(v.bit_count() for v in pvs),pvs_possible_pairs=len(sectors)**2,spawn=[sx,sy,angle,spawn_sector],warnings=warnings)
    return text,report


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--wad',required=True); ap.add_argument('--map',default='MAP01')
    ap.add_argument('--output',required=True); ap.add_argument('--report')
    ap.add_argument('--static-preview',action='store_true')
    ap.add_argument('--pvs-all-visible',action='store_true')
    args = ap.parse_args()
    try:
        text,report = compile_wad(args.wad,args.map,args.static_preview,args.pvs_all_visible)
        Path(args.output).write_text(text)
        if args.report:
            Path(args.report).write_text(json.dumps(report,indent=2)+'\n')
        print(json.dumps(report,indent=2))
    except (MapError,OSError,struct.error) as e:
        ap.exit(1,'map compiler: '+str(e)+'\n')


if __name__ == '__main__':
    main()
