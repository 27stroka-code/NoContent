"""Original parametric architecture and matte colour system for Parkour.

All solids return the same centimetre-quantized recipe used for collisions.
No borrowed assets. Playable landing footprints belong to build_parkour.py.
"""
import math
import numpy as np
from world_mesh_assets import WorldMesh

PALETTE=['#ee634b','#ffbd32','#21bfa8','#4698ed','#9c61de','#e653a1','#bfdb39','#e7e9df']

def configure(design):
    global PALETTE
    PALETTE=[s['color']for s in design['sections']]

def srgb(hex):
    return np.array([int(hex[i:i+2],16)/255 for i in (1,3,5)])

def linear(c):
    c=np.asarray(c);return np.where(c<=.04045,c/12.92,((c+.055)/1.055)**2.4)

# Indirect fill for fixed exterior architecture. X faces get unequal
# amounts of lateral sky light, while the lower hemisphere gets less.
FILL_POSITIVE = np.array([.96, 1.0, .79])
FILL_NEGATIVE = np.array([.65, .60, .83])

class MatteMesh(WorldMesh):
    def tri(self, material, points, uv=None, normals=None, tint=(1, 1, 1), alpha=None):
        # WorldMesh's legacy writer raises to 2.2. Store IEC sRGB in linear RGB
        # before applying the orientation-dependent diffuse fill.
        group = self.groups.setdefault(material, [])
        first = len(group)
        super().tri(material, points, uv, normals, linear(tint)**(1/2.2), alpha)
        vertices = group[first:]
        if not vertices:
            return

        normal = np.array([vertex[3:6] for vertex in vertices])
        lobe = np.where(normal >= 0.0, FILL_POSITIVE, FILL_NEGATIVE)
        # Squared direction cosines sum to one. This keeps the energy bounded
        # and blends continuously across the analytic bevel normals.
        fill = np.sum(lobe * normal**2, axis=1)
        for vertex, gain in zip(vertices, fill):
            vertex[8:11] = [channel * gain for channel in vertex[8:11]]

def palette_at(section,t=0,accent=0):
    a=srgb(PALETTE[section%len(PALETTE)])
    b=srgb(PALETTE[(section+1)%len(PALETTE)])
    # The same next-section colour enters early as accents and grows smoothly.
    if accent:return tuple(b if accent==1 else srgb(PALETTE[(section+3)%len(PALETTE)]))
    return tuple(a*(1-t*.55)+b*t*.55)

def rounded(mesh,center,size,color,bevel=.03):
    h=np.asarray(size)/2;b=min(bevel,min(size)/5);inner=h-b
    for axis in range(3):
        a,c=[i for i in range(3)if i!=axis]
        for sign in (-1,1):
            av=[-h[a],-inner[a],inner[a],h[a]];cv=[-h[c],-inner[c],inner[c],h[c]]
            def vertex(u,v):
                p=np.zeros(3);p[axis]=sign*h[axis];p[a]=u;p[c]=v
                q=np.clip(p,-inner,inner);n=p-q;n/=np.linalg.norm(n)
                return np.asarray(center)+q+n*b,n
            for i in range(3):
                for j in range(3):
                    v=[vertex(av[i],cv[j]),vertex(av[i+1],cv[j]),vertex(av[i+1],cv[j+1]),vertex(av[i],cv[j+1])]
                    if np.cross(v[1][0]-v[0][0],v[2][0]-v[0][0])[axis]*sign<0:v.reverse()
                    mesh.quad('matte',[x[0]for x in v],normals=[x[1]for x in v],tint=color)

def architecture(section):
    """Five compositions share the same material and centimetre-scale box recipe."""
    solids = []

    def box(x, y, z, sx, sy, sz, color):
        solids.append([round(v, 2) for v in (x, y, z, sx, sy, sz)] + [color])

    # Group opposing masses so that openings read as part of the same structure.
    side = -1 if section % 2 else 1
    if section < 4:
        box(0, 24, 0, 22, 48, 18, 0)
        box(0, 44, side * 13, 29, 9, 11, 1)
        box(side * 12, 68, 0, 11, 43, 21, 0)
        box(0, 86, 0, 26, 7, 20, 2)
        for y in (25, 55, 94):
            box(0, y, -side * 32, 53, 4, 10, 0)
            box(12, y - 7, -side * 34, 9, 15, 8, 1)
    elif section < 10:
        # The open nave rotates a quarter turn between adjacent sections.
        swap = section % 2
        def frame(x, y, z, sx, sy, sz, c):
            if swap:
                box(z, y, x, sz, sy, sx, c)
            else:
                box(x, y, z, sx, sy, sz, c)
        for z in (-34, 34):
            for x in (-29, 29):
                frame(x, 47, z, 4, 42, 6, 1)
                frame(x, 11, z, 5, 22, 7, 1)
                frame(x, 80, z, 4, 24, 6, 0)
            frame(0, 26, z, 62, 4, 6, 2)
            frame(0, 68, z, 62, 4, 6, 0)
        box(0, 25, 0, 14, 50, 16, 0)
        box(0, 68, 0, 12, 30, 12, 2)
    elif section < 17:
        # Broad offset slabs leave an irregular slit through the middle.
        for index in range(4):
            y = 12 + 23 * index
            x = side * (30 - 3 * index)
            box(x, y, -9 + index * 5, 10, 4, 57 - 4 * index, index % 3)
            box(x - side * 5, y + 4, -6 + index * 5, 5, 5, 45 - 5 * index, index % 3)
            box(-side * 28, y + 9, 6 - index * 5, 8, 4, 35 + 6 * index, (index + 1) % 3)
        box(0, 23, 0, 13, 46, 15, 0)
        box(0, 62, 0, 9, 29, 11, 1)
    elif section < 21:
        # Twin blade clusters with a long, relatively empty span between them.
        for sign in (-1, 1):
            box(sign * 33, 36, side * sign * 12, 5, 61, 9, 0)
            box(sign * 28, 45, side * sign * 18, 4, 46, 5, 1)
            box(sign * 35, 67, side * sign * 12, 6, 4, 30, 2)
        box(0, 30, 0, 10, 59, 10, 0)
        box(0, 75, 0, 7, 25, 7, 1)
    else:
        # A narrowing core keeps the summit's outward view open.
        box(0, 26, 0, 12, 52, 12, 0)
        box(0, 64, 0, 9, 24, 9, 1)
        box(0, 84, 0, 5, 16, 5, 0)
        for sign in (-1, 1):
            box(sign * 30, 35, side * 24, 4, 45, 7, 0)
            box(sign * 26, 59, side * 24, 12, 4, 7, 1)
    return solids
