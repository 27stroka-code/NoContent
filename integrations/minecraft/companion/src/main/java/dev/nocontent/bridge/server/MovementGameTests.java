package dev.nocontent.bridge.server;

import com.google.gson.*;
import com.mojang.authlib.GameProfile;
import io.netty.channel.embedded.EmbeddedChannel;
import net.minecraft.core.BlockPos;
import net.minecraft.gametest.framework.*;
import net.minecraft.network.Connection;
import net.minecraft.network.protocol.PacketFlow;
import net.minecraft.server.level.*;
import net.minecraft.server.network.CommonListenerCookie;
import net.minecraft.world.level.GameType;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.phys.Vec3;
import net.neoforged.neoforge.gametest.GameTestHolder;
import net.neoforged.neoforge.gametest.PrefixGameTestTemplate;
import java.util.*;

@GameTestHolder("nc_bridge_companion")
@PrefixGameTestTemplate(false)
public class MovementGameTests {
    @GameTest(template="empty",timeoutTicks=100)
    public static void strafe_and_diagonal_follow_camera(GameTestHelper h)throws Exception{
        floor(h);
        // At yaw 0 the camera looks south (+Z), so screen-right is west (-X).
        float[] headings={0,90,180,-90};
        Vec3[] right={new Vec3(-1,0,0),new Vec3(0,0,-1),new Vec3(1,0,0),new Vec3(0,0,1)};
        Vec3[] forward={new Vec3(0,0,1),new Vec3(-1,0,0),new Vec3(0,0,-1),new Vec3(1,0,0)};
        for(int i=0;i<headings.length;i++)for(int side:new int[]{-1,1})for(int advance:new int[]{0,1}){
            try(var rig=new PlayerRig(h,1,headings[i])){
                rig.mode(true);Vec3 start=rig.p.position();
                rig.input(advance,side,false);Companion.step(rig.p);
                Vec3 moved=rig.p.position().subtract(start);
                h.assertTrue(moved.dot(right[i])*side>.1,"A/D strafe reversed at yaw="+headings[i]+", forward="+advance+", side="+side);
                if(advance==1)h.assertTrue(moved.dot(forward[i])>.1,"W must continue moving forward during diagonal strafe");
            }
        }
        h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void dash_and_slide_follow_side_keys(GameTestHelper h)throws Exception{
        floor(h);
        for(int side:new int[]{-1,1}){
            try(var rig=new PlayerRig(h,1,0)){
                rig.mode(true);Vec3 start=rig.p.position();
                rig.input(0,side,false,"dash");Companion.step(rig.p);
                h.assertTrue((rig.p.getX()-start.x)*-side>1,"sideways dash must follow A/D");
            }
            try(var rig=new PlayerRig(h,1,0)){
                rig.mode(true);Vec3 start=rig.p.position();
                rig.input(0,side,true);Companion.step(rig.p);
                Vec3 moved=rig.p.position().subtract(start);
                h.assertTrue(moved.x*-side>.1&&moved.z>.5,"slide must deflect towards the pressed side key");
                double deflection=Math.toDegrees(Math.atan2(Math.abs(moved.x),moved.z));
                h.assertTrue(Math.abs(deflection-15)<.1,"slide deflection must remain 15 degrees");
            }
        }
        h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void fall_damage_only_disabled_in_ultrakill(GameTestHelper h)throws Exception{
        floor(h);
        for(int y=1;y<=16;y++)h.setBlock(3,y,3,Blocks.AIR);
        try(var rig=new PlayerRig(h,12,0)){
            var p=rig.p;
            p.causeFallDamage(10,1,p.damageSources().fall());
            h.assertTrue(p.getHealth()<p.getMaxHealth(),"survival baseline must take fall damage");
            rig.heal();p.fallDistance=8;
            rig.mode(true);
            p.causeFallDamage(10,1,p.damageSources().fall());
            h.assertTrue(p.getHealth()==p.getMaxHealth(),"active ULTRAKILL must cancel vanilla fall damage");
            h.assertTrue(p.fallDistance==0,"activation must discard the earlier vanilla fall distance");
            rig.input(0,0,false);
            int steps=0;while(!p.onGround()&&steps++<80)Companion.step(p);
            h.assertTrue(p.onGround(),"the player must actually land on the test floor");
            h.assertTrue(p.getHealth()==p.getMaxHealth(),"12-block controlled landing must not damage the player");
            h.assertTrue(p.fallDistance==0,"controlled falling must not leave accumulated fall damage");
            p.hurt(p.damageSources().generic(),2);
            h.assertTrue(p.getHealth()<p.getMaxHealth(),"other damage must still work while ULTRAKILL is active");
            rig.heal();p.fallDistance=12;rig.mode(false);
            h.assertTrue(p.fallDistance==0,"mode exit must not carry ULTRAKILL fall history into vanilla");
            p.causeFallDamage(10,1,p.damageSources().fall());
            h.assertTrue(p.getHealth()<p.getMaxHealth(),"fresh vanilla falls must damage again after V disables ULTRAKILL");
            rig.heal();rig.mode(true);
            var state=rig.state();var lease=state.getClass().getDeclaredField("lastInputTick");lease.setAccessible(true);lease.setLong(state,p.serverLevel().getGameTime()-11);
            p.fallDistance=12;Companion.step(p);
            h.assertTrue(!Companion.ownsMovement(p)&&p.fallDistance==0,"lease revocation must release fall protection and clear owned fall history");
            p.causeFallDamage(10,1,p.damageSources().fall());
            h.assertTrue(p.getHealth()<p.getMaxHealth(),"fall protection must not survive lease revocation");
        }
        h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void queued_inputs_after_slow_tick_are_bounded(GameTestHelper h)throws Exception{
        floor(h);
        try(var rig=new PlayerRig(h,1,0)){
            rig.mode(true);
            for(int i=0;i<30;i++)rig.input(1,0,false);
            h.assertTrue(Companion.ownsMovement(rig.p),"ordinary queued inputs after a slow tick must not revoke movement");
            Vec3 start=rig.p.position();Companion.step(rig.p);
            h.assertTrue(rig.p.getZ()>start.z,"latest held input must survive the batch");
            for(int i=30;i<65;i++)rig.input(1,0,false);
            h.assertTrue(!Companion.ownsMovement(rig.p),"the independent input budget must still reject floods");
        }h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void executed_ack_and_ordered_dash_jump(GameTestHelper h)throws Exception{
        floor(h);var rig=new PlayerRig(h,1,0,true);
        try{
            rig.mode(true);var f=rig.state().getClass().getDeclaredField("frames");f.setAccessible(true);
            var frames=(dev.nocontent.bridge.MovementFrames.Queue)f.get(rig.state());
            rig.input(1,0,false,"dash");rig.input(1,0,false,"jump");
            h.assertTrue(frames.ack()==0&&frames.step()==0,"receipt must not acknowledge a movement that was not executed");
            Companion.step(rig.p);Vec3 position=rig.p.position();
            h.assertTrue(frames.ack()==1&&frames.step()==1,"only the executed dash may be acknowledged");
            Companion.step(rig.p);
            h.assertTrue(frames.step()==1&&rig.p.position().distanceToSqr(position)<1e-9,"extra calls or packet bursts cannot grant extra simulation time");
            h.runAfterDelay(1,()->{
                try{
                    Companion.step(rig.p);
                    h.assertTrue(frames.ack()==2&&frames.step()==2,"the next server tick must execute the queued jump once");
                    h.assertTrue(rig.p.getDeltaMovement().z*20>29&&rig.p.getDeltaMovement().y*20>10,"separate dash and jump frames must preserve a long jump");
                    rig.close();h.succeed();
                }catch(Exception e){try{rig.close();}catch(Exception ignored){}h.fail(e.toString());}
            });
        }catch(Exception e){rig.close();throw e;}
    }

    private static void floor(GameTestHelper h){
        for(int x=0;x<8;x++)for(int z=0;z<8;z++)h.setBlock(x,0,z,Blocks.STONE);
    }

    /** A real survival ServerPlayer: GameTestHelper's mock overrides isCreative(). */
    static final class PlayerRig implements AutoCloseable {
        final ServerPlayer p;
        final EmbeddedChannel channel;
        long generation,sequence;
        PlayerRig(GameTestHelper h,int height,float yaw)throws Exception{this(h,height,yaw,false);}
        PlayerRig(GameTestHelper h,int height,float yaw,boolean framed)throws Exception{
            var level=h.getLevel();var server=level.getServer();
            var cookie=CommonListenerCookie.createInitial(new GameProfile(UUID.randomUUID(),"nc-movement-qa"),false);
            p=new ServerPlayer(server,level,cookie.gameProfile(),cookie.clientInformation());
            var connection=new Connection(PacketFlow.SERVERBOUND);channel=new EmbeddedChannel(connection);
            server.getPlayerList().placeNewPlayer(connection,p,cookie);
            p.setGameMode(GameType.SURVIVAL);p.getAbilities().invulnerable=false;p.getAbilities().mayfly=false;p.getAbilities().flying=false;
            var spawn=ServerPlayer.class.getDeclaredField("spawnInvulnerableTime");spawn.setAccessible(true);spawn.setInt(p,0);
            var origin=h.absolutePos(new BlockPos(3,height,3));p.setPos(origin.getX()+.5,origin.getY(),origin.getZ()+.5);p.setYRot(yaw);p.setOnGround(height==1);p.setDeltaMovement(Vec3.ZERO);
            grants().add(p.getUUID());
            var hello=JsonParser.parseString("{\"type\":\"hello\"}").getAsJsonObject();if(framed)hello.addProperty("movement_protocol",2);Companion.handle(p,hello);
            var g=state().getClass().getDeclaredField("generation");g.setAccessible(true);generation=g.getLong(state());
        }
        void mode(boolean active){var j=new JsonObject();j.addProperty("type","mode");j.addProperty("generation",generation);j.addProperty("active",active);Companion.handle(p,j);}
        void input(int forward,int side,boolean crouch,String...edges){
            var j=new JsonObject();j.addProperty("type","input");j.addProperty("generation",generation);j.addProperty("sequence",++sequence);
            j.addProperty("forward",forward);j.addProperty("side",side);j.addProperty("yaw",p.getYRot());j.addProperty("pitch",0);j.addProperty("crouch",crouch);
            var a=new JsonArray();for(var edge:edges)a.add(edge);j.add("edges",a);Companion.handle(p,j);
        }
        void heal(){p.setHealth(p.getMaxHealth());p.invulnerableTime=0;}
        Object state()throws Exception{return sessions().get(p.getUUID());}
        @SuppressWarnings("unchecked") private static Map<UUID,?> sessions()throws Exception{var f=Companion.class.getDeclaredField("sessions");f.setAccessible(true);return (Map<UUID,?>)f.get(null);}
        @SuppressWarnings("unchecked") private static Set<UUID> grants()throws Exception{var f=Companion.class.getDeclaredField("granted");f.setAccessible(true);return (Set<UUID>)f.get(null);}
        public void close()throws Exception{
            p.server.getPlayerList().remove(p);sessions().remove(p.getUUID());grants().remove(p.getUUID());channel.finishAndReleaseAll();
        }
    }
}
