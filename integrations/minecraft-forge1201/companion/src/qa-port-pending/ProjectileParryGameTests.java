package dev.nocontent.bridge.server;

import com.google.gson.JsonObject;
import dev.nocontent.bridge.server.mixin.ShulkerTarget;
import net.minecraft.core.*;
import net.minecraft.gametest.framework.*;
import net.minecraft.world.entity.EntityType;
import net.minecraft.world.entity.projectile.*;
import net.minecraft.world.item.*;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.phys.*;
import net.minecraftforge.common.MinecraftForge;
import net.minecraftforge.event.entity.ProjectileImpactEvent;
import net.minecraftforge.event.tick.EntityTickEvent;
import net.minecraftforge.gametest.*;

@GameTestHolder("nc_bridge_companion") @PrefixGameTestTemplate(false)
public class ProjectileParryGameTests {
    private static void floor(GameTestHelper h){for(int x=0;x<8;x++)for(int z=0;z<8;z++)h.setBlock(x,0,z,Blocks.STONE);}
    private static void punch(MovementGameTests.PlayerRig rig){var j=new JsonObject();j.addProperty("type","action");j.addProperty("generation",rig.generation);j.addProperty("sequence",++rig.sequence);j.addProperty("action","punch");j.addProperty("weapon",0);Companion.handle(rig.p,j);}
    private static Arrow arrow(MovementGameTests.PlayerRig rig,Vec3 position,Vec3 velocity){var a=new Arrow(EntityType.ARROW,rig.p.serverLevel());a.setPos(position);a.setDeltaMovement(velocity);rig.p.serverLevel().addFreshEntity(a);return a;}
    @GameTest(template="empty",timeoutTicks=100)
    public static void arrow_keeps_identity_and_hurts_original_shooter(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var enemy=h.spawn(EntityType.SKELETON,new BlockPos(3,1,6));enemy.setNoAi(true);float health=enemy.getHealth();
            var shot=arrow(rig,rig.p.getEyePosition().add(0,0,1.6),new Vec3(0,0,-1.5));shot.setOwner(enemy);var id=shot.getUUID();
            rig.mode(true);punch(rig);
            h.assertTrue(shot.getUUID().equals(id)&&shot.getOwner()==rig.p&&shot.getDeltaMovement().z>2,"F must redirect the actual arrow and credit its new owner");
            shot.tick();shot.tick();
            h.assertTrue(enemy.getHealth()<health&&enemy.getLastHurtByMob()==rig.p,"the reflected arrow must use native projectile damage attributed to the parrier");
            enemy.discard();shot.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void window_catches_fast_arrow_once(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);punch(rig);
            var shot=arrow(rig,rig.p.getEyePosition().add(0,0,4),new Vec3(0,0,-3));
            MinecraftForge.EVENT_BUS.post(new EntityTickEvent.Pre(shot));
            h.assertTrue(shot.getOwner()==rig.p&&shot.getDeltaMovement().z>0,"a fast arrow entering during the active window must be parried before collision");
            var second=arrow(rig,rig.p.getEyePosition().add(0,0,1),new Vec3(0,0,-1));MinecraftForge.EVENT_BUS.post(new EntityTickEvent.Pre(second));
            h.assertTrue(second.getOwner()!=rig.p,"one punch cannot reflect an unlimited number of projectiles");shot.discard();second.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void walls_rear_and_embedded_arrows_are_not_parried(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);var rear=arrow(rig,rig.p.getEyePosition().add(0,0,-2),new Vec3(0,0,1));
            h.assertTrue(!WorldProjectileParry.reflect(rig.p,rear,true),"F cannot parry behind the camera");rear.discard();
            h.setBlock(3,2,5,Blocks.STONE);var behindWall=arrow(rig,rig.p.getEyePosition().add(0,0,2.8),new Vec3(0,0,-1));
            h.assertTrue(!WorldProjectileParry.reflect(rig.p,behindWall,true),"F cannot reach through a wall");behindWall.discard();
            var stuck=arrow(rig,rig.p.getEyePosition().add(0,0,1),new Vec3(0,0,2));stuck.tick();
            h.assertTrue(!WorldProjectileParry.eligible(stuck),"an arrow embedded in a block is not a flying projectile");stuck.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void native_payloads_and_homing_target_survive_parry(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);var owner=h.spawn(EntityType.SHULKER,new BlockPos(3,1,6));owner.setNoAi(true);
            Projectile[] shots={new SmallFireball(EntityType.SMALL_FIREBALL,h.getLevel()),new LargeFireball(EntityType.FIREBALL,h.getLevel()),new WitherSkull(EntityType.WITHER_SKULL,h.getLevel()),new Snowball(EntityType.SNOWBALL,h.getLevel()),new ThrownTrident(EntityType.TRIDENT,h.getLevel()),new ShulkerBullet(h.getLevel(),owner,rig.p,Direction.Axis.Y)};
            for(var shot:shots){shot.setOwner(owner);shot.setPos(rig.p.getEyePosition().add(0,0,1.5));shot.setDeltaMovement(0,0,-.8);h.getLevel().addFreshEntity(shot);var type=shot.getType();var uuid=shot.getUUID();
                h.assertTrue(WorldProjectileParry.reflect(rig.p,shot,false),"expected native projectile support: "+type);
                h.assertTrue(shot.getType()==type&&shot.getUUID().equals(uuid)&&shot.getOwner()==rig.p&&!shot.isRemoved(),"parrying must keep native entity, payload and ownership");
                if(shot instanceof ShulkerBullet bullet)h.assertTrue(((ShulkerTarget)bullet).ncTarget()==owner,"a homing bullet must stop targeting the parrier");shot.discard();
            }owner.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void impact_is_cancelled_only_during_authorized_window(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);var unarmed=arrow(rig,rig.p.getEyePosition().add(0,0,1),new Vec3(0,0,-1));
            var ordinary=new ProjectileImpactEvent(unarmed,new EntityHitResult(rig.p));MinecraftForge.EVENT_BUS.post(ordinary);
            h.assertTrue(!ordinary.isCanceled(),"normal impacts cannot be cancelled without a punch");unarmed.discard();
            punch(rig);var shot=arrow(rig,rig.p.getEyePosition().add(0,0,1),new Vec3(0,0,-1));
            var impact=new ProjectileImpactEvent(shot,new EntityHitResult(rig.p));MinecraftForge.EVENT_BUS.post(impact);
            h.assertTrue(impact.isCanceled()&&shot.getOwner()==rig.p,"the fallback collision hook must suppress the incoming hit after a real parry");shot.discard();
        }h.succeed();
    }
}
