package dev.nocontent.bridge;

import com.google.gson.Gson;
import com.google.gson.JsonObject;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.MoverType;
import net.minecraft.world.entity.Pose;
import net.minecraft.world.level.ClipContext;
import net.minecraft.world.phys.HitResult;
import net.minecraft.world.phys.Vec3;
import java.util.ArrayDeque;
import java.util.List;

/** One motion model for the authoritative server and local input prediction.
 * Units: blocks/metres, seconds, metres/second. Fixed simulation step: 50 ms.
 * Rendering may evaluate a COPY over the unfinished fraction of that step.
 */
public final class MovementModel {
    private MovementModel(){}
    private static final Gson JSON=new Gson();
    public static class State {
        public int forward,side,dash,wallJumps=3,inertiaTicks;
        public boolean crouch,wasGround=true,dashJump,slide,grounded,low;
        public double vx,vy,vz,slideX,slideZ,inertiaEnergy,stamina=3;
        public long wallReady;
        public float yaw,pitch;
        public final ArrayDeque<String> edges=new ArrayDeque<>();
        public State(){}
        public State(State s){
            forward=s.forward;side=s.side;dash=s.dash;wallJumps=s.wallJumps;inertiaTicks=s.inertiaTicks;
            crouch=s.crouch;wasGround=s.wasGround;dashJump=s.dashJump;slide=s.slide;grounded=s.grounded;low=s.low;
            vx=s.vx;vy=s.vy;vz=s.vz;slideX=s.slideX;slideZ=s.slideZ;inertiaEnergy=s.inertiaEnergy;stamina=s.stamina;
            wallReady=s.wallReady;yaw=s.yaw;pitch=s.pitch;edges.addAll(s.edges);
        }
        public JsonObject json(){return JSON.toJsonTree(this,State.class).getAsJsonObject();}
        public static State read(JsonObject j){
            State s=JSON.fromJson(j,State.class);
            for(double v:new double[]{s.vx,s.vy,s.vz,s.slideX,s.slideZ,s.inertiaEnergy,s.stamina,s.yaw,s.pitch})
                if(!Double.isFinite(v))throw new IllegalArgumentException("nonfinite motion");
            if(Math.abs(s.vx)>40||Math.abs(s.vz)>40||s.vy< -80||s.vy>30||s.stamina<0||s.stamina>3||s.edges.size()>32)
                throw new IllegalArgumentException("motion bounds");
            return s;
        }
    }
    public record Moved(Vec3 delta,boolean ground,boolean verticalCollision){}
    public interface Body {
        Vec3 wall();
        boolean canStand();
        Moved move(Vec3 delta,boolean low);
    }
    /** The server uses Minecraft's real movement, collision and landing path. */
    public static class EntityBody implements Body {
        protected final Entity player;
        public EntityBody(Entity player){this.player=player;}
        public Vec3 wall(){
            for(Vec3 d:List.of(new Vec3(1,0,0),new Vec3(-1,0,0),new Vec3(0,0,1),new Vec3(0,0,-1))){
                Vec3 from=player.position().add(0,.8,0);
                var hit=player.level().clip(new ClipContext(from,from.add(d.scale(.65)),ClipContext.Block.COLLIDER,ClipContext.Fluid.NONE,player));
                if(hit.getType()!=HitResult.Type.MISS)return d.scale(-1);
            }return null;
        }
        public boolean canStand(){var box=player.getBoundingBox();return player.level().noCollision(player,new net.minecraft.world.phys.AABB(box.minX,box.minY,box.minZ,box.maxX,box.minY+1.8,box.maxZ));}
        public Moved move(Vec3 delta,boolean low){
            player.setShiftKeyDown(low);player.setPose(low?Pose.CROUCHING:Pose.STANDING);
            Vec3 old=player.position();player.move(MoverType.SELF,delta);
            return new Moved(player.position().subtract(old),player.onGround(),player.verticalCollision);
        }
    }
    public static Moved step(State c,int mask,long tick,double dt,Body body){
        if(!(dt>0&&dt<=.05))throw new IllegalArgumentException("motion step");
        final double speed=10.8;
        double yaw=Math.toRadians(c.yaw),fx=-Math.sin(yaw),fz=Math.cos(yaw);
        // Wire side = D-A. Minecraft yaw 0 looks along +Z; right is -X.
        double wx=fx*c.forward-Math.cos(yaw)*c.side,wz=fz*c.forward-Math.sin(yaw)*c.side,len=Math.hypot(wx,wz);
        if(len>0){wx/=len;wz/=len;}
        boolean ground=c.grounded;
        if(ground&&!c.wasGround){c.wallJumps=3;c.dashJump=false;c.inertiaEnergy=Math.max(0,(c.vx*c.vx+c.vz*c.vz-speed*speed)/2);c.inertiaTicks=c.inertiaEnergy>speed*speed*.105?10:0;}
        for(String edge;(edge=c.edges.poll())!=null;){
            if(edge.equals("dash")&&(mask&Wire.DASH)!=0&&c.stamina>=1){c.dash=4;c.stamina-=1;double dx=len>0?wx:fx,dz=len>0?wz:fz;c.vx=dx*29.7;c.vz=dz*29.7;c.inertiaTicks=0;}
            if(edge.equals("jump")){
                if(ground){
                    c.vy=9.3*Math.sqrt(1.7*1.3);ground=false;
                    if(c.dash>0&&c.stamina>=1){c.stamina-=1;c.dashJump=true;}
                    c.dash=0;
                    if(c.inertiaTicks>0){c.inertiaEnergy*=.75;double v=Math.sqrt(speed*speed+2*c.inertiaEnergy),old=Math.hypot(c.vx,c.vz);if(old>.001){c.vx*=v/old;c.vz*=v/old;}c.dashJump=true;c.inertiaTicks=0;}
                }else if((mask&Wire.WALL_JUMP)!=0&&c.wallJumps>0&&tick>=c.wallReady){Vec3 n=body.wall();if(n!=null){c.vx=n.x*9+wx*2;c.vz=n.z*9+wz*2;c.vy=9.3*Math.sqrt(1.7*1.3);--c.wallJumps;c.wallReady=tick+4;c.dash=0;c.inertiaTicks=0;c.dashJump=true;}}
            }
            if(edge.equals("slide")&&!ground&&(mask&Wire.SLAM)!=0){c.vy=-60;c.inertiaTicks=0;}
        }
        boolean slide=c.crouch&&ground&&(mask&Wire.SLIDE)!=0;
        if(slide){
            if(!c.slide){double v=Math.hypot(c.vx,c.vz);c.slideX=v>.1?c.vx/v:fx;c.slideZ=v>.1?c.vz/v:fz;}
            double angle=Math.toRadians(-15*c.side),dx=c.slideX*Math.cos(angle)+c.slideZ*Math.sin(angle),dz=-c.slideX*Math.sin(angle)+c.slideZ*Math.cos(angle),v=Math.max(14.4,Math.hypot(c.vx,c.vz)*Math.pow(.998,dt/.05));c.vx=dx*v;c.vz=dz*v;
        }else if(c.dash==0&&!(c.dashJump&&!ground)&&c.inertiaTicks==0){double alpha=1-Math.exp(-(ground?18:.7)*dt);c.vx+=(wx*speed-c.vx)*alpha;c.vz+=(wz*speed-c.vz)*alpha;}
        c.slide=slide;if(c.inertiaTicks>0)--c.inertiaTicks;
        if(c.dashJump&&!ground&&len>0){double v=Math.hypot(c.vx,c.vz),angle=Math.atan2(c.vx,c.vz),change=Math.atan2(wx,wz)-angle;change=Math.atan2(Math.sin(change),Math.cos(change));angle+=dev.nocontent.bridge.NcMath.clamp(change,-1.5*dt,1.5*dt);c.vx=Math.sin(angle)*v;c.vz=Math.cos(angle)*v;}
        if(c.dash>0){--c.dash;c.vy=0;}else c.vy-=24*dt;
        if(!slide&&c.dash==0)c.stamina=Math.min(3,c.stamina+.7*dt);
        c.vx=dev.nocontent.bridge.NcMath.clamp(c.vx,-40,40);c.vz=dev.nocontent.bridge.NcMath.clamp(c.vz,-40,40);c.vy=dev.nocontent.bridge.NcMath.clamp(c.vy,-80,30);
        c.low=(c.crouch&&(mask&Wire.SLIDE)!=0)||(c.low&&!body.canStand());
        Moved moved=body.move(new Vec3(c.vx*dt,ground&&c.vy==0?-.001:c.vy*dt,c.vz*dt),c.low);
        if(Math.abs(moved.delta.x-c.vx*dt)>.001)c.vx=moved.delta.x/dt;
        if(Math.abs(moved.delta.z-c.vz*dt)>.001)c.vz=moved.delta.z/dt;
        if(moved.verticalCollision)c.vy=0;c.wasGround=ground;c.grounded=moved.ground;
        return moved;
    }
}
