package dev.nocontent.bridge.client;
import com.google.gson.JsonObject;
import dev.nocontent.bridge.MovementFrames;
import dev.nocontent.bridge.MovementModel;
import net.minecraft.world.phys.Vec3;
import java.util.ArrayDeque;

/** Prediction/replay without a dependency on a render window or player object. */
final class MotionTrack {
    interface Simulator { Vec3 move(MovementModel.State state,Vec3 position,long tick,double dt,int mask); }
    record Sample(Vec3 position,MovementModel.State state,Vec3 correction){}
    private record Pending(long sequence,JsonObject input){}
    private final ArrayDeque<Pending> pending=new ArrayDeque<>();
    private MovementModel.State state;
    private Vec3 position=Vec3.ZERO,correction=Vec3.ZERO;
    private long tick,committedAt,renderAt;
    private boolean rendered;
    double lastError,maxError;int hardCorrections;
    boolean ready(){return state!=null;}
    MovementModel.State state(){return state;}
    Vec3 position(){return position;}
    int pending(){return pending.size();}
    void clear(){state=null;pending.clear();correction=Vec3.ZERO;rendered=false;lastError=maxError=0;hardCorrections=0;}
    void authority(JsonObject pose,int mask,long now,JsonObject current,Simulator world){
        boolean had=ready();Sample before=had?raw(now,current,mask,world):null;
        state=MovementModel.State.read(pose.getAsJsonObject("motion"));
        position=new Vec3(pose.get("x").getAsDouble(),pose.get("y").getAsDouble(),pose.get("z").getAsDouble());
        tick=pose.has("motion_step")?pose.get("motion_step").getAsLong():pose.get("sim_tick").getAsLong();
        long ack=pose.get("ack").getAsLong();pending.removeIf(i->i.sequence<=ack);
        for(Pending i:pending){MovementFrames.Input.read(i.input).apply(state);position=world.move(state,position,++tick,.05,mask);}
        if(!had){committedAt=now;return;}
        Sample after=raw(now,current,mask,world);Vec3 error=before.position.subtract(after.position);
        lastError=error.length();maxError=Math.max(maxError,lastError);
        // Compare positions at the same render time, including its fractional step.
        // A metre is an ordinary part of a dash, not evidence of a teleport.
        double limit=Math.max(1,Math.hypot(state.vx,state.vz)*.15+.5);
        if(lastError<limit&&correction.add(error).length()<limit)correction=correction.add(error);
        else {correction=Vec3.ZERO;++hardCorrections;}
    }
    void commit(JsonObject input,int mask,long scheduledAt,Simulator world){
        if(!ready())return;if(pending.size()>=32){clear();return;}
        pending.add(new Pending(input.get("sequence").getAsLong(),input.deepCopy()));
        MovementFrames.Input.read(input).apply(state);position=world.move(state,position,++tick,.05,mask);committedAt=scheduledAt;
    }
    Sample render(long now,JsonObject current,int mask,Simulator world){
        Sample sample=raw(now,current,mask,world);
        if(rendered)correction=correction.scale(Math.exp(-30*Math.min(.1,(now-renderAt)/1e9)));
        renderAt=now;rendered=true;return new Sample(sample.position,sample.state,correction);
    }
    private Sample raw(long now,JsonObject current,int mask,Simulator world){
        var copy=new MovementModel.State(state);Vec3 result=position;
        JsonObject input=current.deepCopy();if(!input.has("sequence"))input.addProperty("sequence",0);
        MovementFrames.Input.read(input).apply(copy);
        double dt=dev.nocontent.bridge.NcMath.clamp((now-committedAt)/1e9,0,.05);
        if(dt>0)result=world.move(copy,result,tick+1,dt,mask);
        return new Sample(result,copy,Vec3.ZERO);
    }
}
