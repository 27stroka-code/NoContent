package dev.nocontent.bridge.client;
import dev.nocontent.bridge.MovementModel;
import net.minecraft.world.phys.Vec3;

/** Deterministic floor/wall fixture; rendering previews must not spend real resources. */
public final class MovementTest {
    static void check(boolean ok,String message){if(!ok)throw new AssertionError(message);}
    static final class Body implements MovementModel.Body {
        Vec3 pos=Vec3.ZERO;
        double wall=1;
        public Vec3 wall(){return pos.z>=.69?new Vec3(0,0,-1):null;}
        public boolean canStand(){return true;}
        public MovementModel.Moved move(Vec3 delta,boolean low){
            Vec3 end=pos.add(delta);end=new Vec3(end.x,Math.max(0,end.y),Math.min(wall,end.z));
            Vec3 moved=end.subtract(pos);pos=end;return new MovementModel.Moved(moved,delta.y<0&&end.y==0,Math.abs(moved.y-delta.y)>1e-7);
        }
    }
    public static void main(String[] args){
        var committed=new MovementModel.State();committed.grounded=true;committed.forward=1;
        var preview=new MovementModel.State(committed);var body=new Body();
        MovementModel.step(preview,127,1,.008,body);
        check(body.pos.z>0,"W must change the first 8 ms frame before any server reply");
        check(committed.vz==0&&committed.stamina==3,"frame preview cannot mutate committed motion");
        for(int side:new int[]{-1,1}){var s=new MovementModel.State();s.grounded=true;s.side=side;var b=new Body();MovementModel.step(s,127,1,.05,b);check(b.pos.x*-side>0,"A/D follow camera right/left");}
        var jump=new MovementModel.State();jump.grounded=true;jump.forward=1;jump.edges.add("dash");jump.edges.add("jump");
        var b=new Body();b.wall=100;MovementModel.step(jump,127,1,.05,b);
        check(jump.dashJump&&jump.vz>29&&jump.vy>10&&jump.stamina<1.1,"ordered shift then space preserves long jump and costs");
        var copy=MovementModel.State.read(jump.json());check(copy.dashJump&&Math.abs(copy.vz-jump.vz)<1e-9,"full authority state roundtrip");
        b.wall=b.pos.z+1;
        for(int i=0;i<10;i++)MovementModel.step(copy,127,i+2,.05,b);
        check(b.pos.z<=b.wall&&copy.vz==0,"predicted fast motion stops at collision");
        var landing=new MovementModel.State();landing.grounded=true;landing.wasGround=false;landing.vz=20;
        b=new Body();MovementModel.step(landing,127,1,.05,b);
        double energy=landing.inertiaEnergy;landing.edges.add("jump");MovementModel.step(landing,127,2,.05,b);
        check(Math.abs(landing.inertiaEnergy-energy*.75)<1e-9,"next jump spends 25 percent energy, not speed");
        var edge=new MovementModel.State();edge.edges.add("jump");var renderCopy=new MovementModel.State(edge);renderCopy.edges.clear();check(edge.edges.size()==1,"preview cannot consume a real input edge");
        var wallJumps=new MovementModel.State();wallJumps.grounded=false;wallJumps.wasGround=false;wallJumps.dash=3;
        var wallBody=new MovementModel.Body(){
            public Vec3 wall(){return new Vec3(-1,0,0);}
            public boolean canStand(){return true;}
            public MovementModel.Moved move(Vec3 delta,boolean low){return new MovementModel.Moved(delta,false,false);}
        };
        for(int i=0;i<3;i++){
            wallJumps.edges.add("jump");MovementModel.step(wallJumps,127,1+i*4,.05,wallBody);
            check(wallJumps.wallJumps==2-i&&wallJumps.vy>10&&wallJumps.vx<0&&wallJumps.dash==0,"wall bounce count and outward/upward impulse during dash");
        }
        wallJumps.edges.add("jump");MovementModel.step(wallJumps,127,13,.05,wallBody);
        check(wallJumps.wallJumps==0&&wallJumps.vy<13,"fourth midair wall jump must be rejected");
        wallJumps.grounded=true;MovementModel.step(wallJumps,127,14,.05,new Body());
        check(wallJumps.wallJumps==3,"landing restores three wall jumps");
        System.out.println("PASS first-frame motion, A/D, ordered dash jump, snapshot, collision, energy and isolated previews");
    }
}
