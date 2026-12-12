package dev.nocontent.bridge.server;
import com.google.gson.*;
import net.minecraft.gametest.framework.*;
import net.minecraft.core.BlockPos;
import net.minecraft.world.level.block.Blocks;
import net.minecraftforge.gametest.GameTestHolder;
import net.minecraftforge.gametest.PrefixGameTestTemplate;
import java.util.*;

@GameTestHolder("nc_bridge_companion")
@PrefixGameTestTemplate(false)
public class CompanionGameTests {
    @GameTest(template="empty",timeoutTicks=100)
    public static void permissions_collision_lease(GameTestHelper h)throws Exception{
        for(int x=0;x<8;x++)for(int z=0;z<8;z++)h.setBlock(x,0,z,Blocks.STONE);
        for(int y=1;y<5;y++)for(int z=0;z<8;z++)h.setBlock(4,y,z,Blocks.STONE);
        var rig=new MovementGameTests.PlayerRig(h,1,0);var p=rig.p;var grantField=Companion.class.getDeclaredField("granted");grantField.setAccessible(true);((Set<?>)grantField.get(null)).remove(p.getUUID());var origin=h.absolutePos(new BlockPos(1,1,3));p.setPos(origin.getX()+.5,origin.getY(),origin.getZ()+.5);p.setOnGround(true);
        try{
            Companion.handle(p,JsonParser.parseString("{\"type\":\"hello\"}").getAsJsonObject());
            var f=Companion.class.getDeclaredField("sessions");f.setAccessible(true);var sessions=(Map<?,?>)f.get(null);Object state=sessions.get(p.getUUID());var g=state.getClass().getDeclaredField("generation");g.setAccessible(true);long generation=g.getLong(state);
            var mode=new JsonObject();mode.addProperty("type","mode");mode.addProperty("generation",generation);mode.addProperty("active",true);Companion.handle(p,mode);
            h.assertTrue(!Companion.ownsMovement(p),"ungranted player must retain vanilla movement");
            f=Companion.class.getDeclaredField("granted");f.setAccessible(true);@SuppressWarnings("unchecked") Set<UUID> granted=(Set<UUID>)f.get(null);granted.add(p.getUUID());
            Companion.handle(p,JsonParser.parseString("{\"type\":\"hello\"}").getAsJsonObject());state=sessions.get(p.getUUID());generation=g.getLong(state);mode.addProperty("generation",generation);Companion.handle(p,mode);
            h.assertTrue(Companion.ownsMovement(p),"explicit permission must activate exactly one controller");
            var input=JsonParser.parseString("{\"type\":\"input\",\"sequence\":1,\"forward\":1,\"side\":0,\"yaw\":-90,\"pitch\":0,\"crouch\":false,\"edges\":[\"dash\"]}").getAsJsonObject();input.addProperty("generation",generation);Companion.handle(p,input);
            for(int i=0;i<4;i++){Companion.step(p);if(i==0)h.assertTrue(p.onGround(),"a grounded dash must preserve floor contact for a following jump");}
            h.assertTrue(p.getX()>origin.getX()+1,"dash must actually move the server player");
            h.assertTrue(p.getBoundingBox().maxX<=h.absolutePos(new BlockPos(4,1,3)).getX()+.001,"fast dash must stop at a one-block wall");
            var action=new JsonObject();action.addProperty("type","action");action.addProperty("generation",generation);action.addProperty("action","fire");action.addProperty("weapon",1);action.addProperty("sequence",2);Companion.handle(p,action);
            var field=state.getClass().getDeclaredField("effectSequence");field.setAccessible(true);long firstEffect=field.getLong(state);
            action.addProperty("sequence",3);Companion.handle(p,action);h.assertTrue(field.getLong(state)==firstEffect,"duplicate fire within cooldown must not fire twice");
            action.addProperty("sequence",4);action.addProperty("weapon",2);Companion.handle(p,action);
            field=state.getClass().getDeclaredField("shots");field.setAccessible(true);var shots=(java.util.List<?>)field.get(state);h.assertTrue(shots.size()==12,"switching weapons must keep independent cooldowns and create 12 pellets");
            action.addProperty("sequence",5);action.addProperty("weapon",0);action.addProperty("action","punch");Companion.handle(p,action);
            int boosted=0;for(Object shot:shots){field=shot.getClass().getDeclaredField("boosted");field.setAccessible(true);if(field.getBoolean(shot))boosted++;}
            h.assertTrue(boosted==1,"one punch may boost exactly one pellet");
            var lease=state.getClass().getDeclaredField("lastInputTick");lease.setAccessible(true);lease.setLong(state,p.serverLevel().getGameTime()-11);
            h.assertTrue(!Companion.ownsMovement(p),"expired input lease must restore vanilla packet handling");Companion.step(p);
            h.assertTrue(!sessions.containsKey(p.getUUID()),"expired session must release authoritative state");
            Companion.handle(p,JsonParser.parseString("{\"type\":\"hello\"}").getAsJsonObject());var renewed=sessions.get(p.getUUID());h.assertTrue(g.getLong(renewed)>generation,"renegotiation must create a fresh generation");Companion.handle(p,mode);h.assertTrue(!Companion.ownsMovement(p),"old generation must not regain movement");
            Companion.handle(p,JsonParser.parseString("{\"type\":\"hello\"}").getAsJsonObject());renewed=sessions.get(p.getUUID());mode.addProperty("generation",g.getLong(renewed));Companion.handle(p,mode);
            action.addProperty("generation",g.getLong(renewed));action.addProperty("sequence",1);action.addProperty("weapon",1);action.addProperty("action","fire");Companion.handle(p,action);
            field=renewed.getClass().getDeclaredField("effectSequence");field.setAccessible(true);h.assertTrue(field.getLong(renewed)==0,"renegotiation and revocation must not reset weapon cooldowns");
            f=Companion.class.getDeclaredField("denied");f.setAccessible(true);@SuppressWarnings("unchecked") Set<UUID> denied=(Set<UUID>)f.get(null);denied.add(p.getUUID());
            try{h.assertTrue(!Companion.ownsMovement(p),"explicit revocation overrides an existing grant");}
            finally{denied.remove(p.getUUID());granted.remove(p.getUUID());}
            h.succeed();
        }finally{rig.close();}
    }
}
