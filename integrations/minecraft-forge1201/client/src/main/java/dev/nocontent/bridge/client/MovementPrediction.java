package dev.nocontent.bridge.client;

import com.google.gson.JsonObject;
import dev.nocontent.bridge.MovementModel;
import dev.nocontent.bridge.client.mixin.EntityCollision;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.world.entity.Pose;
import net.minecraft.world.phys.Vec3;

/** Predict locally, discard acknowledged inputs and replay unacknowledged ones.
 * Frame previews never mutate the committed state or send a vanilla move packet.
 */
final class MovementPrediction {
    private final MotionTrack track=new MotionTrack();
    private Saved preview;
    boolean ready(){return track.ready();}
    boolean crouched(){return ready()&&track.state().low;}
    boolean sliding(){return ready()&&track.state().slide&&track.state().grounded;}
    double stamina(){return ready()?track.state().stamina:3;}
    double error(){return track.lastError;}
    double maxError(){return track.maxError;}
    int hardCorrections(){return track.hardCorrections;}
    int pending(){return track.pending();}
    void clear(LocalPlayer p){restore(p);track.clear();}
    void authority(LocalPlayer p,JsonObject pose,int mask,JsonObject current){
        restore(p);track.authority(pose,mask,System.nanoTime(),current,simulator(p));put(p,track.position(),track.state());
    }
    void commit(LocalPlayer p,JsonObject input,int mask,long scheduledAt){
        if(!ready())return;restore(p);track.commit(input,mask,scheduledAt,simulator(p));if(ready())put(p,track.position(),track.state());
    }
    void preview(LocalPlayer p,JsonObject input,int mask){
        if(!ready()||preview!=null)return;
        preview=new Saved(p);var sample=track.render(System.nanoTime(),input,mask,simulator(p));
        put(p,sample.position(),sample.state());
        if(sample.correction().lengthSqr()>1e-8)p.setPos(p.position().add(((EntityCollision)p).ncCollide(sample.correction())));
        p.xo=p.getX();p.yo=p.getY();p.zo=p.getZ();
    }
    void restore(LocalPlayer p){if(preview!=null){if(p!=null)preview.restore(p);preview=null;}}
    private static void put(LocalPlayer p,Vec3 position,MovementModel.State s){p.setPos(position);p.setOnGround(s.grounded);p.setShiftKeyDown(s.low);p.setPose(s.low?Pose.CROUCHING:Pose.STANDING);p.setDeltaMovement(s.vx/20,s.vy/20,s.vz/20);}
    private static MotionTrack.Simulator simulator(LocalPlayer p){return (s,position,tick,dt,mask)->{put(p,position,s);simulate(p,s,mask,tick,dt);return p.position();};}
    private static void simulate(LocalPlayer p,MovementModel.State s,int mask,long tick,double dt){
        MovementModel.step(s,mask,tick,dt,new MovementModel.EntityBody(p){
            @Override public MovementModel.Moved move(Vec3 delta,boolean low){
                p.setShiftKeyDown(low);p.setPose(low?Pose.CROUCHING:Pose.STANDING);
                Vec3 moved=((EntityCollision)p).ncCollide(delta);boolean vertical=Math.abs(delta.y-moved.y)>1e-7;
                p.setPos(p.position().add(moved));p.setOnGround(vertical&&delta.y<0);
                return new MovementModel.Moved(moved,p.onGround(),vertical);
            }
        });
        p.setDeltaMovement(s.vx/20,s.vy/20,s.vz/20);
    }
    private record Saved(Vec3 pos,Vec3 velocity,double xo,double yo,double zo,boolean ground,boolean crouch,Pose pose){
        Saved(LocalPlayer p){this(p.position(),p.getDeltaMovement(),p.xo,p.yo,p.zo,p.onGround(),p.isShiftKeyDown(),p.getPose());}
        void restore(LocalPlayer p){p.setPos(pos);p.setDeltaMovement(velocity);p.xo=xo;p.yo=yo;p.zo=zo;p.setOnGround(ground);p.setShiftKeyDown(crouch);p.setPose(pose);}
    }
}
