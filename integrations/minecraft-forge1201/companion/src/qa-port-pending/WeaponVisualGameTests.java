package dev.nocontent.bridge.server;

import com.google.gson.JsonObject;
import com.mojang.math.Transformation;
import dev.nocontent.bridge.Wire;
import net.minecraft.core.BlockPos;
import net.minecraft.gametest.framework.*;
import net.minecraft.nbt.*;
import net.minecraft.network.protocol.Packet;
import net.minecraft.network.protocol.game.*;
import net.minecraft.server.level.ServerEntity;
import net.minecraft.world.entity.EntityType;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.phys.Vec3;
import net.minecraftforge.gametest.GameTestHolder;
import net.minecraftforge.gametest.PrefixGameTestTemplate;
import net.minecraftforge.network.bundle.PacketAndPayloadAcceptor;
import org.joml.Vector3f;
import java.util.*;

@GameTestHolder("nc_bridge_companion")
@PrefixGameTestTemplate(false)
public class WeaponVisualGameTests {
    @GameTest(template="empty",timeoutTicks=100)
    public static void beams_use_vanilla_observer_packets_and_stop_at_wall(GameTestHelper h)throws Exception{
        arena(h);
        try(var shooter=new MovementGameTests.PlayerRig(h,1,0);var observer=new MovementGameTests.PlayerRig(h,1,90)){
            observer.p.setPos(observer.p.position().add(2,0,0));
            h.assertTrue(!observer.p.connection.hasChannel(Wire.TYPE),"observer must not require the NoContent payload channel");
            shooter.mode(true);fire(shooter,"fire",1);fire(shooter,"fire",3);
            var effects=visuals(shooter);
            h.assertTrue(effects.size()==3,"one revolver tracer and two rail layers must be present in the server world");
            fire(shooter,"fire",1);
            h.assertTrue(visuals(shooter).size()==3,"a rejected cooldown must not create another visual shot");
            double wallZ=h.absolutePos(new BlockPos(3,2,7)).getZ();
            for(var effect:effects){
                h.assertTrue(h.getLevel().getEntity(effect.getId())==effect,"visual must exist on the actual server");
                var nbt=effect.saveWithoutId(new CompoundTag());
                var transform=Transformation.EXTENDED_CODEC.parse(NbtOps.INSTANCE,nbt.get("transformation")).getOrThrow().getMatrix();
                var a=transform.transformPosition(new Vector3f(.5f,.5f,0));
                var b=transform.transformPosition(new Vector3f(.5f,.5f,1));
                h.assertTrue(Math.abs(effect.getZ()+b.z-wallZ)<.002,"beam endpoint must coincide with the server wall hit");
                h.assertTrue(effect.getZ()+a.z>shooter.p.getZ(),"beam must start in front of the shooter");
                h.assertTrue(nbt.getCompound("brightness").getInt("block")==15,"beam must remain visible in darkness");
                h.assertTrue(!effect.shouldBeSaved()&&!effect.isPickable()&&!effect.isPushable(),"effects must not become saved or interactable gameplay objects");
                var packets=new ArrayList<Packet<?>>();
                new ServerEntity(h.getLevel(),effect,1,false,packets::add).sendPairingData(observer.p,
                    new PacketAndPayloadAcceptor<ClientGamePacketListener>(packets::add));
                h.assertTrue(packets.stream().anyMatch(p->p instanceof ClientboundAddEntityPacket add&&add.getType()==EntityType.BLOCK_DISPLAY),"observer must receive a vanilla display spawn");
                h.assertTrue(packets.stream().anyMatch(p->p instanceof ClientboundSetEntityDataPacket),"observer must receive the material and beam transformation");
                h.assertTrue(packets.stream().noneMatch(p->p instanceof net.minecraft.network.protocol.common.ClientboundCustomPayloadPacket),"visual synchronization must not need a mod payload");
            }
            shooter.mode(false);
            h.assertTrue(effects.stream().allMatch(e->e.isRemoved()),"V off must remove all owned visuals");
        }
        h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void pellets_follow_authority_parry_and_cleanup(GameTestHelper h)throws Exception{
        arena(h);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var start=h.absolutePos(new BlockPos(3,1,1));rig.p.setPos(start.getX()+.5,start.getY(),start.getZ()+.5);
            rig.mode(true);fire(rig,"fire",2);
            var shots=shots(rig);var effects=visuals(rig);
            h.assertTrue(shots.size()==12&&effects.size()==12,"every server pellet must have one synchronized visual");
            fire(rig,"punch",0);Companion.step(rig.p);
            int boosted=0;
            for(var effect:effects){
                h.assertTrue(effect.getZ()>start.getZ()+1,"pellets must visibly advance along the server trajectory");
                if(effect.getTags().contains("nocontent_boosted"))boosted++;
            }
            h.assertTrue(boosted==1,"the boosted pellet must change its synchronized appearance");
            for(Object shot:shots){
                var visual=(WeaponVisuals.Effect)value(shot,"visual");var position=(Vec3)value(shot,"position");
                h.assertTrue(visual.position().distanceTo(position)<.001,"flying pellet visual must match its authoritative position");
            }
            for(int i=0;i<5;i++)Companion.step(rig.p);
            h.assertTrue(shots.isEmpty(),"the wall must stop every pellet, including the parried one");
            for(var effect:effects){effect.tick();effect.tick();}
            h.assertTrue(effects.stream().allMatch(e->e.isRemoved()),"impact visuals must expire without adding more entities per tick");
            rig.mode(false);
        }
        h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void effect_lifetime_is_independent_of_controller(GameTestHelper h)throws Exception{
        arena(h);
        List<WeaponVisuals.Effect> effects;
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            effects=WeaponVisuals.beam(rig.p,rig.p.getEyePosition(),rig.p.getEyePosition().add(0,0,3),3,false);
            h.assertTrue(effects.size()==2,"the rail beam must spawn without an active movement controller");
        }
        h.runAfterDelay(8,()->{
            h.assertTrue(effects.stream().allMatch(e->e.isRemoved()),"real server ticks must expire effects after owner logout");
            h.succeed();
        });
    }

    private static void arena(GameTestHelper h){
        for(int x=0;x<8;x++)for(int z=0;z<8;z++)h.setBlock(x,0,z,Blocks.STONE);
        for(int x=0;x<8;x++)for(int y=1;y<5;y++)h.setBlock(x,y,7,Blocks.STONE);
    }
    private static void fire(MovementGameTests.PlayerRig rig,String action,int weapon){
        var j=new JsonObject();j.addProperty("type","action");j.addProperty("generation",rig.generation);j.addProperty("sequence",++rig.sequence);
        j.addProperty("action",action);j.addProperty("weapon",weapon);Companion.handle(rig.p,j);
    }
    @SuppressWarnings("unchecked") private static List<WeaponVisuals.Effect> visuals(MovementGameTests.PlayerRig rig)throws Exception{return new ArrayList<>((List<WeaponVisuals.Effect>)value(rig.state(),"visuals"));}
    @SuppressWarnings("unchecked") private static List<?> shots(MovementGameTests.PlayerRig rig)throws Exception{return (List<?>)value(rig.state(),"shots");}
    private static Object value(Object owner,String name)throws Exception{var f=owner.getClass().getDeclaredField(name);f.setAccessible(true);return f.get(owner);}
}
