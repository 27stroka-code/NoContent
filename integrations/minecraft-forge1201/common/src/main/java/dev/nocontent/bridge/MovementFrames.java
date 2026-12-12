package dev.nocontent.bridge;
import com.google.gson.JsonObject;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;

/** Protocol 2: one acknowledged input is exactly one executed 50 ms move. */
public final class MovementFrames {
    private MovementFrames(){}
    public record Input(long sequence,int forward,int side,float yaw,float pitch,boolean crouch,List<String> edges){
        public static Input read(JsonObject j){
            var actions=new ArrayList<String>();var array=j.getAsJsonArray("edges");
            if(array.size()>16)throw new IllegalArgumentException("edge budget");
            for(var e:array){String action=e.getAsString();if(!List.of("dash","jump","slide").contains(action))throw new IllegalArgumentException("edge");actions.add(action);}
            return new Input(j.get("sequence").getAsLong(),(int)number(j,"forward",-1,1),(int)number(j,"side",-1,1),(float)number(j,"yaw",-1e8,1e8),(float)number(j,"pitch",-90,90),j.get("crouch").getAsBoolean(),List.copyOf(actions));
        }
        private static double number(JsonObject j,String key,double min,double max){double n=j.get(key).getAsDouble();if(!Double.isFinite(n)||n<min||n>max)throw new IllegalArgumentException(key);return n;}
        public void apply(MovementModel.State s){s.forward=forward;s.side=side;s.yaw=yaw;s.pitch=pitch;s.crouch=crouch;s.edges.addAll(edges);}
    }
    public static final class Queue {
        private final ArrayDeque<Input> frames=new ArrayDeque<>();
        private long creditTick,ack,step;
        private int credit=1,edges;
        public void reset(long tick,long sequence){frames.clear();edges=0;credit=1;creditTick=tick;ack=sequence;step=0;}
        public boolean offer(Input input){if(frames.size()>=32||edges+input.edges.size()>32)return false;frames.add(input);edges+=input.edges.size();return true;}
        public void beginTick(long tick){credit=Math.min(4,credit+(int)dev.nocontent.bridge.NcMath.clamp(tick-creditTick,0,4));creditTick=tick;}
        public Input poll(){if(credit==0||frames.isEmpty())return null;--credit;Input input=frames.remove();edges-=input.edges.size();return input;}
        public void applied(Input input){ack=input.sequence;++step;}
        public long ack(){return ack;}
        public long step(){return step;}
        public int size(){return frames.size();}
    }
}
