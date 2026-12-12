"""Rounded box geometry shared by FPEI's static scene and equipment builders."""
import math
def rounded_box(size,offset,detailed=True):
 h=[v/2 for v in size];radius=min(.018,min(size)*.13);core=[v-radius for v in h]
 grids=[]
 for k in range(3):
  c=core[k];b=h[k];q=radius*.41421356237
  grids.append([-b,-c-q,-c,0,c,c+q,b]if detailed else[-b,-c,c,b])
 for axis in range(3):
  uv=[k for k in range(3)if k!=axis]
  for sign in [-1,1]:
   def vertex(u,v):
    p=[0,0,0];p[axis]=sign*h[axis];p[uv[0]]=u;p[uv[1]]=v
    closest=[max(-core[k],min(core[k],p[k]))for k in range(3)];d=[p[k]-closest[k]for k in range(3)];ln=math.sqrt(sum(x*x for x in d));normal=[x/ln for x in d]
    position=[closest[k]+normal[k]*radius+offset[k]for k in range(3)]
    return position,normal,[position[uv[0]]*2,position[uv[1]]*2]
   for i in range(len(grids[uv[0]])-1):
    for j in range(len(grids[uv[1]])-1):
     corners=[vertex(grids[uv[0]][i],grids[uv[1]][j]),vertex(grids[uv[0]][i+1],grids[uv[1]][j]),vertex(grids[uv[0]][i+1],grids[uv[1]][j+1]),vertex(grids[uv[0]][i],grids[uv[1]][j+1])]
     for indices in [(0,1,2),(0,2,3)]:
      a,b,c=[corners[n][0]for n in indices];ab=[b[k]-a[k]for k in range(3)];ac=[c[k]-a[k]for k in range(3)];cross=[ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]]
      if cross[axis]*sign<0:indices=indices[::-1]
      for n in indices:yield corners[n]
