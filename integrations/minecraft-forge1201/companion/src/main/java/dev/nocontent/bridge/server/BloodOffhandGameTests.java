package dev.nocontent.bridge.server;

import com.google.gson.JsonObject;
import net.minecraft.core.BlockPos;
import net.minecraft.gametest.framework.*;
import net.minecraft.network.chat.Component;

import net.minecraft.world.InteractionHand;
import net.minecraft.world.entity.EntityType;
import net.minecraft.world.entity.Mob;
import net.minecraft.world.item.*;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.phys.Vec3;
import net.minecraftforge.common.MinecraftForge;
import net.minecraftforge.event.entity.living.LivingHurtEvent;
import net.minecraftforge.gametest.*;
import java.util.function.Consumer;

@GameTestHolder("nc_bridge_companion") @PrefixGameTestTemplate(false)
public class BloodOffhandGameTests {
    private static void floor(GameTestHelper h){for(int x=0;x<8;x++)for(int z=0;z<8;z++)h.setBlock(x,0,z,Blocks.STONE);}
    private static Mob enemy(GameTestHelper h,int z){var mob=h.spawn(EntityType.HUSK,new BlockPos(3,1,z));mob.setNoAi(true);return mob;}
    private static void action(MovementGameTests.PlayerRig rig,String action,int weapon){
        var j=new JsonObject();j.addProperty("type","action");j.addProperty("generation",rig.generation);j.addProperty("sequence",++rig.sequence);j.addProperty("action",action);j.addProperty("weapon",weapon);Companion.handle(rig.p,j);BloodHealing.flush();
    }
    private static void inventory(MovementGameTests.PlayerRig rig,String key,int value){
        var j=new JsonObject();j.addProperty("type","inventory");j.addProperty("generation",rig.generation);j.addProperty("sequence",++rig.sequence);j.addProperty(key,value);Companion.handle(rig.p,j);BloodHealing.flush();
    }
    private static int items(MovementGameTests.PlayerRig rig){int n=0;for(int i=0;i<rig.p.getInventory().getContainerSize();i++)n+=rig.p.getInventory().getItem(i).getCount();return n;}

    @GameTest(template="empty",timeoutTicks=100)
    public static void blood_from_punch_heals_actual_lost_health(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);rig.p.setHealth(6);var mob=enemy(h,5);float before=mob.getHealth();action(rig,"punch",0);
            h.assertTrue(Math.abs(rig.p.getHealth()-(6+before-mob.getHealth()))<1e-4&&rig.p.getHealth()>6,"nearby F damage must heal by actual health lost");mob.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void blood_from_revolver_shotgun_and_reflected_arrow(GameTestHelper h)throws Exception{
        floor(h);for(int weapon:new int[]{1,2,3})try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);rig.p.setHealth(4);var mob=enemy(h,5);action(rig,"fire",weapon);
            if(weapon==2)Companion.step(rig.p);BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()>4,"weapon "+weapon+" must heal on a close real mob hit");mob.discard();
        }
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);rig.p.setHealth(4);var mob=enemy(h,6);
            var arrow=new net.minecraft.world.entity.projectile.Arrow(EntityType.ARROW,h.getLevel());arrow.setOwner(mob);arrow.setPos(rig.p.getEyePosition().add(0,0,1));arrow.setDeltaMovement(0,0,-1.5);h.getLevel().addFreshEntity(arrow);
            h.assertTrue(WorldProjectileParry.reflect(rig.p,arrow,false),"fixture arrow must reflect");arrow.tick();arrow.tick();BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()>4,"native reflected projectile damage must also emit healing blood");mob.discard();arrow.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void blood_rejects_walls_distance_inactive_and_cancelled_damage(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.p.setHealth(4);var mob=enemy(h,5);mob.hurt(rig.p.damageSources().playerAttack(rig.p),2);BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()==4,"inactive vanilla players cannot absorb blood");
            rig.mode(true);mob.invulnerableTime=0;mob.setPos(rig.p.position().add(0,0,5));mob.hurt(rig.p.damageSources().playerAttack(rig.p),2);BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()==4,"distant blood cannot heal");
            mob.setPos(rig.p.position().add(0,0,2));mob.invulnerableTime=0;h.setBlock(3,2,4,Blocks.STONE);mob.hurt(rig.p.damageSources().playerAttack(rig.p),2);BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()==4,"blood cannot pass through a wall");h.setBlock(3,2,4,Blocks.AIR);
            Consumer<LivingHurtEvent> deny=e->{if(e.getEntity()==mob)e.setCanceled(true);};MinecraftForge.EVENT_BUS.addListener(deny);
            try{mob.invulnerableTime=0;mob.hurt(rig.p.damageSources().playerAttack(rig.p),4);BloodHealing.flush();h.assertTrue(rig.p.getHealth()==4,"cancelled damage must not generate healing");}
            finally{MinecraftForge.EVENT_BUS.unregister(deny);}mob.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void blood_caps_overkill_and_max_health_and_ignores_absorption(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);rig.p.setHealth(4);var mob=enemy(h,5);mob.setHealth(1);mob.hurt(rig.p.damageSources().playerAttack(rig.p),1000);BloodHealing.flush();
            h.assertTrue(Math.abs(rig.p.getHealth()-5)<1e-4,"a 1-HP mob cannot generate 1000 health worth of blood");mob.discard();
            mob=enemy(h,5);mob.addEffect(new net.minecraft.world.effect.MobEffectInstance(net.minecraft.world.effect.MobEffects.ABSORPTION,200,2));mob.hurt(rig.p.damageSources().playerAttack(rig.p),2);BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()==5,"absorbed damage does not spill blood");mob.discard();
            rig.p.setHealth(19);mob=enemy(h,5);mob.hurt(rig.p.damageSources().playerAttack(rig.p),4);BloodHealing.flush();
            h.assertTrue(rig.p.getHealth()==rig.p.getMaxHealth(),"blood cannot exceed max health");mob.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void offhand_z_and_reverse_wheel_preserve_slots_and_components(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var inv=rig.p.getInventory();inv.clearContent();inv.setItem(0,new ItemStack(Items.DIRT,12));
            var named=new ItemStack(Items.DIAMOND_PICKAXE);named.setHoverName(Component.literal("Keep my NBT"));named.setDamageValue(17);inv.setItem(9,named);
            inv.setItem(35,new ItemStack(Items.OAK_LOG,8));rig.p.setItemInHand(InteractionHand.OFF_HAND,new ItemStack(Items.TORCH,7));
            int total=items(rig);rig.mode(true);inventory(rig,"slot",0);
            h.assertTrue(rig.p.getOffhandItem().is(Items.DIRT)&&inv.getItem(0).is(Items.TORCH),"Z swaps the selected real stack with the previous offhand");
            inventory(rig,"steps",1);
            h.assertTrue(ItemStack.matches(rig.p.getOffhandItem(),named)&&inv.getItem(0).is(Items.DIRT)&&inv.getItem(9).is(Items.TORCH),"wheel must skip empty slots and preserve item data");
            inventory(rig,"steps",1);h.assertTrue(rig.p.getOffhandItem().is(Items.OAK_LOG)&&ItemStack.matches(inv.getItem(9),named),"wheel includes the last inventory slot and restores the previous source");
            inventory(rig,"steps",-1);h.assertTrue(ItemStack.matches(rig.p.getOffhandItem(),named),"reversing the wheel must select the preceding item, not a shuffled one");
            inventory(rig,"slot",9);h.assertTrue(rig.p.getOffhandItem().is(Items.TORCH)&&ItemStack.matches(inv.getItem(9),named),"Z on the source slot returns its item and restores the original offhand");
            h.assertTrue(items(rig)==total&&inv.selected==0,"selection cannot duplicate, drop or change the vanilla hotbar selection");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void offhand_wrap_consumption_and_invalid_requests(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var inv=rig.p.getInventory();inv.clearContent();inv.setItem(0,new ItemStack(Items.DIRT,3));inv.setItem(35,new ItemStack(Items.STONE,2));rig.mode(true);
            inventory(rig,"slot",0);rig.p.getOffhandItem().shrink(1);inventory(rig,"steps",-1);
            h.assertTrue(rig.p.getOffhandItem().is(Items.STONE)&&inv.getItem(0).getCount()==2,"wraparound must return only the unconsumed stack");
            var selector=new OffhandSelection();int total=items(rig);
            h.assertTrue(!selector.select(rig.p,-1)&&!selector.select(rig.p,36)&&!selector.select(rig.p,40)&&!selector.cycle(rig.p,Integer.MIN_VALUE),"reject armor, malformed indexes and excessive wheel requests");
            rig.p.inventoryMenu.setCarried(new ItemStack(Items.APPLE));
            h.assertTrue(!selector.select(rig.p,0)&&!selector.cycle(rig.p,1),"do not interfere with an item carried by the GUI cursor");rig.p.inventoryMenu.setCarried(ItemStack.EMPTY);
            rig.mode(false);inventory(rig,"slot",0);
            h.assertTrue(rig.p.getOffhandItem().is(Items.STONE)&&items(rig)==total,"inactive mode cannot mutate the inventory through the bridge");
        }h.succeed();
    }
}
