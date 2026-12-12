"""Metric mapping and sparse pose evaluation used by Blender and offline checks."""
import math

LIMITS = {"translation":2, "rotation":180, "bone_translation":2, "bone":180, "morph_offset":1, "dust":1}


def coord(input, value):
    if input["type"]=="category":
        return input["categories"][value-1] if isinstance(value,int) else value
    scale = input["max"]-input["min"]
    def normalize(v):
        return min(64,max(-64,(v-input["min"])/scale))
    if input["type"]=="vector":
        return [normalize(v) for v in value]
    return normalize(value)


class UnrecordedCategory(ValueError):
    pass


def evaluate(recipe, values):
    inputs=recipe["inputs"]
    mapping=recipe["version"]==3
    categories=[i for i,d in enumerate(inputs) if d["type"]=="category"]
    at=[coord(d,v) for d,v in zip(inputs,values)]
    samples=[(index,state,[coord(d,v) for d,v in zip(inputs,state["at"])])
             for index,state in enumerate(recipe["states"])
             if all(at[i]==coord(inputs[i],state["at"][i]) for i in categories)]
    if not samples and not mapping:
        raise UnrecordedCategory("No control pose for this category.")
    clipped=[]
    if samples and recipe.get("domain")=="clamp":
        for i,d in enumerate(inputs):
            if d["type"]=="category":
                continue
            recorded=[state["at"][i] for _,state,_ in samples]
            vector=d["type"]=="vector"
            columns=list(zip(*recorded)) if vector else [recorded]
            source=values[i] if vector else [values[i]]
            bounded=[min(max(column),max(min(column),v)) for column,v in zip(columns,source)]
            value=bounded if vector else bounded[0]
            if any(a!=b for a,b in zip(bounded,source)):
                clipped.append((d["id"],values[i],value))
            at[i]=coord(d,value)
    weighted=[]
    exact=False
    for index,state,bounds in samples:
        distance=0
        for d,a,b in zip(inputs,at,bounds):
            if d["type"]=="vector":
                distance+=sum((x-y)**2 for x,y in zip(a,b))/3
            elif d["type"]=="scalar":
                distance+=(a-b)**2
        if distance<1e-14:
            exact=True
            weighted=[(1,index,state)]
            break
        weighted.append((1/distance,index,state))
    total=sum(w for w,_,_ in weighted)
    pose=[sum(w*s["pose"][i] for w,_,s in weighted)/total if total else 0 for i in range(len(recipe["targets"]))]
    timing=[sum(w*s["timing"][i] for w,_,s in weighted)/total if total else 0 for i in range(4)]
    log_factors={}
    signs={}
    for curve in recipe["curves"]:
        if "gate" in curve:
            i=curve["gate"]-1
            if inputs[i]["type"]=="category":
                if at[i]!=coord(inputs[i],curve["threshold"]):
                    continue
            elif values[i]<curve["threshold"]:
                continue
        x=values[curve["input"]-1]
        if "component" in curve:
            x=x[curve["component"]-1]
        a,b=curve["keys"][:2]
        for low,high in zip(curve["keys"],curve["keys"][1:]):
            a,b=low,high
            if x<=b[0]:
                break
        rise=b[1]-a[1]
        fraction=(x-a[0])/(b[0]-a[0])
        if not mapping or not curve.get("extrapolate",True):
            fraction=min(1,max(0,fraction))
        value=min(1e9,max(-1e9,a[1]+rise*fraction)) if rise else a[1]
        p=curve["target"]-1
        if curve["mix"]=="add":
            pose[p]+=value
        elif not mapping:
            pose[p]*=value
        elif value:
            log_factors[p]=log_factors.get(p,0)+math.log(abs(value))
            signs[p]=signs.get(p,1)*(1 if value>0 else -1)
        else:
            signs[p]=0
    for i,sign in signs.items():
        pose[i]=pose[i]*sign*math.exp(min(700,log_factors.get(i,0))) if sign else 0
    for i,target in enumerate(recipe["targets"]):
        lim=LIMITS[target["kind"]]
        low,high=target.get("bounds",(0 if target["kind"]=="dust" else -lim,lim))
        pose[i]=min(high,max(low,pose[i]))
    coverage={"exact":exact,"clipped":clipped,
              "weights":sorted(((index,w/total) for w,index,_ in weighted),key=lambda item:-item[1])}
    return pose,timing,coverage


