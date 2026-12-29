"""Offline solid-wall shadow proofs for compiled render-leaf streams.

Every rejection covers the full convex camera-region envelope and an expanded
target-leaf box. Two-sided portals are intentionally never occluders.
"""


class VisibilityCompiler:
    def __init__(self, vertices, sectors, segs, leaves, collision, distance, enabled=True):
        self.distance = distance
        self.enabled = enabled
        self.bounds = []
        self.walls = []
        # Portal reachability is not used: directional and even undirected
        # connectivity alone is not established as a raster-visibility proof.
        self.stats = dict(portal_rejected=0, occlusion_rejected=0)
        for leaf, (first, count, _sector) in enumerate(leaves):
            points = [vertices[v] for a,b,*_ in segs[first:first+count] for v in (a,b)]
            self.bounds.append((min(x for x,y in points)-16, min(y for x,y in points)-16,
                                max(x for x,y in points)+16, max(y for x,y in points)+16))
            for a,b,_front,back,*_ in segs[first:first+count]:
                if back >= 0:
                    continue
                x,y = vertices[a]; u,v = vertices[b]
                if (x != u and y != v) or abs(u-x)+abs(v-y) < 96:
                    continue
                self.walls.append((leaf,x,y,u,v))

    def compile_region(self, poly, order):
        # Outward envelope permits integer tests and over-approximates the
        # exact camera polygon. Expand for rounded split/raster boundaries.
        lowx = min(p[0] for p in poly); highx = max(p[0] for p in poly)
        lowy = min(p[1] for p in poly); highy = max(p[1] for p in poly)
        box = (lowx.numerator//lowx.denominator-16,
               lowy.numerator//lowy.denominator-16,
               -((-highx.numerator)//highx.denominator)+16,
               -((-highy.numerator)//highy.denominator)+16)
        sources = [(x,y) for x in (box[0],box[2]) for y in (box[1],box[3])]
        positions = {leaf:i for i,leaf in enumerate(order)}
        walls = []
        if not self.enabled:
            return sources, [], positions
        for leaf,x,y,u,v in self.walls:
            dx,dy = u-x,v-y
            if max(dx*(py-y)-dy*(px-x) for px,py in sources) >= 0:
                continue
            if self.distance:
                mx,my = (x+u)//2,(y+v)//2
                if max((px-mx)**2+(py-my)**2 for px,py in sources) > self.distance**2:
                    continue
            # Shrink endpoints; uncertain finite-wall edge cases stay visible.
            if x == u:
                sign = 1 if v>y else -1
                y += sign*32; v -= sign*32
            else:
                sign = 1 if u>x else -1
                x += sign*32; u -= sign*32
            walls.append((positions[leaf],x,y,u,v))
        return sources, walls, positions

    def hidden(self, leaf, _sector, context):
        sources, walls, positions = context
        a,b,c,d = self.bounds[leaf]
        targets = [(x,y) for x in (a,c) for y in (b,d)]
        for rank,x,y,u,v in walls:
            if rank >= positions[leaf]:
                continue
            dx,dy = u-x,v-y
            if min(dx*(qy-y)-dy*(qx-x) for qx,qy in targets) <= 0:
                continue
            # Bilinear determinants attain extrema at rectangle vertices.
            covered = True
            for px,py in sources:
                ax,ay,bx,by = x-px,y-py,u-px,v-py
                for qx,qy in targets:
                    rx,ry = qx-px,qy-py
                    guard = (abs(rx)+abs(ry))*max(abs(ax)+abs(ay),abs(bx)+abs(by))//10
                    if ax*ry-ay*rx >= -guard or rx*by-ry*bx >= -guard:
                        covered = False
                        break
                if not covered:
                    break
            if covered:
                self.stats['occlusion_rejected'] += 1
                return True
        return False
