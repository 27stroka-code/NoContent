package dev.nocontent.bridge.client;
import com.google.gson.*;
import dev.nocontent.bridge.MovementFrames;
import dev.nocontent.bridge.MovementModel;
import net.minecraft.world.phys.Vec3;
import java.util.ArrayDeque;

/** Runs the production predictor against the production server input queue.
 * No renderer/account is needed; clocks, delays, frames and collisions are real code.
 */
public final class MotionSyncTest {
    static void check(boolean ok,String message){if(!ok)throw new AssertionError(message);}
    private record Delivery(long at,JsonObject json){}
    private static JsonObject input(long sequence){
        var j=new JsonObject();j.addProperty("sequence",sequence);j.addProperty("forward",1);j.addProperty("side",0);j.addProperty("yaw",0);j.addProperty("pitch",0);j.addProperty("crouch",false);j.add("edges",new JsonArray());return j;
    }
    private static JsonObject pose(Vec3 position,MovementModel.State state,MovementFrames.Queue queue){
        var j=new JsonObject();j.addProperty("motion_version",2);j.addProperty("motion_step",queue.step());j.addProperty("ack",queue.ack());j.addProperty("x",position.x);j.addProperty("y",position.y);j.addProperty("z",position.z);j.add("motion",state.json());return j;
    }
    private static MotionTrack.Simulator world(double wall){return (s,p,t,dt,mask)->{
        final Vec3[] position={p};MovementModel.step(s,mask,t,dt,new MovementModel.Body(){
            public Vec3 wall(){return p.z>=wall-.65?new Vec3(0,0,-1):null;}
            public boolean canStand(){return true;}
            public MovementModel.Moved move(Vec3 delta,boolean low){Vec3 end=position[0].add(delta);end=new Vec3(end.x,end.y,Math.min(wall,end.z));Vec3 moved=end.subtract(position[0]);position[0]=end;return new MovementModel.Moved(moved,false,false);}
        });return position[0];
    };}
    private static void run(int frameMs,double speed,double wall){
        var server=new MovementModel.State();server.vz=speed;server.dashJump=true;
        var queue=new MovementFrames.Queue();queue.reset(0,0);var simulator=world(wall);Vec3 serverPosition=new Vec3(0,1000,0);
        var track=new MotionTrack();track.authority(pose(serverPosition,server,queue),127,0,input(0),simulator);
        var clock=new MovementClock();var inputs=new ArrayDeque<Delivery>();var poses=new ArrayDeque<Delivery>();
        long sequence=0,nextFrame=0,lastInputDelivery=0,lastPoseDelivery=0;double previous=-1;int reversals=0;
        for(long ms=0;ms<=8000;ms++){
            while(!inputs.isEmpty()&&inputs.peek().at<=ms){check(queue.offer(MovementFrames.Input.read(inputs.remove().json)),"bounded queue overflow");}
            if(ms%50==0){
                queue.beginTick(ms/50);
                for(int i=0;i<2;i++){var move=queue.poll();if(move==null)break;move.apply(server);serverPosition=simulator.move(server,serverPosition,queue.step()+1,.05,127);queue.applied(move);}
                long delay=new int[]{8,85,20,135,31}[(int)(ms/50)%5];lastPoseDelivery=Math.max(lastPoseDelivery,ms+delay);
                poses.add(new Delivery(lastPoseDelivery,pose(serverPosition,server,queue)));
            }
            while(!poses.isEmpty()&&poses.peek().at<=ms)track.authority(poses.remove().json,127,ms*1_000_000,input(sequence),simulator);
            if(ms>=nextFrame){
                nextFrame=ms+frameMs+(ms%3==0?1:0);
                long deadline=clock.poll(ms*1_000_000);
                if(deadline!=Long.MIN_VALUE){
                    JsonObject move=input(++sequence);track.commit(move,127,deadline,simulator);
                    long delay=new int[]{1,32,70,8,15}[(int)sequence%5];lastInputDelivery=Math.max(lastInputDelivery,ms+delay);inputs.add(new Delivery(lastInputDelivery,move));
                }
                var rendered=track.render(ms*1_000_000,input(sequence),127,simulator);double z=rendered.position().z+rendered.correction().z;
                if(z<previous-1e-6)reversals++;previous=z;
                check(z<=wall+1e-6,"prediction cannot pass through the collision plane");
            }
        }
        check(sequence>=159&&sequence<=161,"phase clock must keep 20 Hz across render jitter: "+sequence);
        check(track.ready()&&track.maxError<1e-6,"server/client drift at high speed: "+track.maxError);
        check(track.hardCorrections==0&&reversals==0,"straight high-speed motion cannot snap or reverse");
        check(queue.step()<=161,"packet bursts cannot create extra simulation time");
        System.out.printf("PASS motion_sync frame_ms=%d speed=%.1f wall=%.0f moves=%d max_error=%.9f reversals=%d%n",frameMs,speed,wall,sequence,track.maxError,reversals);
    }
    public static void main(String[] args){
        int old=0,fixed=0;long oldNext=0;var clock=new MovementClock();
        for(long now=0;now<10_000_000_000L;now+=16_666_667L){if(now>=oldNext){old++;oldNext=now+50_000_000L;}if(clock.poll(now)!=Long.MIN_VALUE)fixed++;}
        // This cadence is adversarial to the old relative deadline after a tiny
        // jitter: show the error with 120 Hz plus a 1 ms alternating offset.
        old=0;fixed=0;oldNext=0;clock.clear();
        for(long now=0,frame=0;now<10_000_000_000L;now+=8_333_333L+(++frame%2)*1_000_000L){if(now>=oldNext){old++;oldNext=now+50_000_000L;}if(clock.poll(now)!=Long.MIN_VALUE)fixed++;}
        check(fixed>=199&&old<fixed,"regression must expose accumulated relative-deadline drift");
        System.out.printf("CLOCK_REGRESSION old_moves=%d fixed_moves=%d missed_distance_at_29_7=%.3f_m%n",old,fixed,(fixed-old)*.05*29.7);
        for(int frame:new int[]{7,16,33})for(double speed:new double[]{29.7,40}){run(frame,speed,10000);run(frame,speed,20);}
    }
}
