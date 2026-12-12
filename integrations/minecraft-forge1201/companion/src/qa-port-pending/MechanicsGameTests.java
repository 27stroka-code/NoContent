package dev.nocontent.bridge.server;

import com.google.gson.JsonObject;
import net.minecraft.core.*;
import net.minecraft.gametest.framework.*;
import net.minecraft.world.InteractionHand;
import net.minecraft.world.entity.*;
import net.minecraft.world.item.*;
import net.minecraft.world.level.block.*;
import net.minecraft.world.phys.*;
import net.minecraftforge.common.MinecraftForge;
import net.minecraftforge.event.level.BlockEvent;
import net.minecraftforge.gametest.*;
import java.util.*;
import java.util.function.Consumer;

@GameTestHolder("nc_bridge_companion")
@PrefixGameTestTemplate(false)
public class MechanicsGameTests {
    private static void floor(GameTestHelper h){for(int x=0;x<8;x++)for(int z=0;z<8;z++)h.setBlock(x,0,z,Blocks.STONE);}
    private static void action(MovementGameTests.PlayerRig rig,String action,int weapon){
        var j=new JsonObject();j.addProperty("type","action");j.addProperty("generation",rig.generation);j.addProperty("sequence",++rig.sequence);j.addProperty("action",action);j.addProperty("weapon",weapon);Companion.handle(rig.p,j);
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void slide_passes_one_block_tunnel_and_falls_from_ledge(GameTestHelper h)throws Exception{
        // Keep the drop INSIDE GameTest's surrounding barrier enclosure.
        for(int x=0;x<8;x++)for(int z=0;z<6;z++)h.setBlock(x,4,z,Blocks.STONE);
        for(int x=0;x<8;x++)for(int z=4;z<6;z++)h.setBlock(x,6,z,Blocks.STONE);
        try(var rig=new MovementGameTests.PlayerRig(h,5,0)){
            rig.p.setOnGround(true);
            double floorY=rig.p.getY();rig.mode(true);rig.input(1,0,true);Companion.step(rig.p);
            h.assertTrue(Math.abs(rig.p.getBoundingBox().getYsize()-1)<1e-5,"slide collider must be exactly one block high");
            h.assertTrue(Math.abs(rig.p.getEyeHeight()-.82)<1e-4,"slide camera must be inside the collider");
            h.assertTrue(rig.p.getZ()>h.absolutePos(new BlockPos(3,5,4)).getZ(),"slide must enter a tunnel only one block high");
            rig.input(1,0,false);Companion.step(rig.p);
            h.assertTrue(Math.abs(rig.p.getBoundingBox().getYsize()-1)<1e-5,"releasing Ctrl cannot stand up into a low ceiling");
            rig.input(1,0,true);for(int i=0;i<9;i++)Companion.step(rig.p);
            h.assertTrue(rig.p.getY()<floorY-.1,"Ctrl slide must leave the ledge and fall instead of fixing Y: "+rig.p.position()+" initial Y="+floorY);
            h.assertTrue(rig.p.getHealth()==rig.p.getMaxHealth(),"controlled falling retains ULTRAKILL fall protection");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void wall_bounce_interrupts_dash(GameTestHelper h)throws Exception{
        floor(h);for(int y=1;y<6;y++)for(int z=0;z<8;z++)h.setBlock(4,y,z,Blocks.STONE);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var wall=h.absolutePos(new BlockPos(4,1,3));rig.p.setPos(wall.getX()-.31,wall.getY()+.5,wall.getZ()+.5);rig.p.setOnGround(false);rig.mode(true);
            rig.input(1,0,false,"dash","jump");double x=rig.p.getX(),y=rig.p.getY();Companion.step(rig.p);
            h.assertTrue(rig.p.getX()<x-.2&&rig.p.getY()>y+.4,"wall jump must push outward AND upward during a dash");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void punch_hits_mobs(GameTestHelper h)throws Exception{
        floor(h);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var mob=h.spawn(EntityType.HUSK,new BlockPos(3,1,5));mob.setNoAi(true);float health=mob.getHealth();
            rig.mode(true);action(rig,"punch",0);
            h.assertTrue(mob.getHealth()<health,"F must apply actual server-side mob damage");
            h.assertTrue(mob.getDeltaMovement().lengthSqr()>0,"F must also produce knockback");mob.discard();
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void punch_material_costs_and_protected_ores(GameTestHelper h)throws Exception{
        floor(h);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);var progress=new BlockInteractions.PunchProgress();var target=h.absolutePos(new BlockPos(3,2,5));
            Object[][] materials={{Blocks.OAK_LEAVES,1},{Blocks.OAK_LOG,1},{Blocks.STRIPPED_OAK_WOOD,1},{Blocks.OAK_PLANKS,1},{Blocks.CRAFTING_TABLE,1},{Blocks.DIRT,2},{Blocks.STONE,2},{Blocks.COBBLESTONE,2},{Blocks.NETHERRACK,2},{Blocks.BASALT,2},{Blocks.TUFF,2},{Blocks.BLACKSTONE,2},{Blocks.SANDSTONE,2},{Blocks.CALCITE,1},{Blocks.DEEPSLATE,3},{Blocks.COBBLED_DEEPSLATE,3},{Blocks.DEEPSLATE_BRICKS,3},{Blocks.ANDESITE,2},{Blocks.DIORITE,2},{Blocks.GRAVEL,1},{Blocks.END_STONE,2},{Blocks.COAL_ORE,2},{Blocks.LAPIS_ORE,2},{Blocks.DEEPSLATE_COAL_ORE,3},{Blocks.DEEPSLATE_LAPIS_ORE,3}};
            for(Object[] entry:materials){Block block=(Block)entry[0];int hits=(int)entry[1];h.getLevel().setBlockAndUpdate(target,block.defaultBlockState());
                h.assertTrue(BlockInteractions.punchHits(block.defaultBlockState())==hits,"incorrect material cost: "+block);
                var ray=new BlockHitResult(target.getCenter(),Direction.NORTH,target,false);
                for(int i=1;i<=hits;i++){progress.hit(rig.p,ray);h.assertTrue(h.getLevel().isEmptyBlock(target)==(i==hits),"block must break on precisely its required punch: "+block+" hit "+i);}
            }
            for(Block ore:List.of(Blocks.DIAMOND_ORE,Blocks.DEEPSLATE_DIAMOND_ORE,Blocks.IRON_ORE,Blocks.GOLD_ORE,Blocks.REDSTONE_ORE,Blocks.EMERALD_ORE,Blocks.COPPER_ORE,Blocks.NETHER_GOLD_ORE,Blocks.NETHER_QUARTZ_ORE,Blocks.ANCIENT_DEBRIS,Blocks.GILDED_BLACKSTONE,Blocks.REINFORCED_DEEPSLATE)){
                h.assertTrue(BlockInteractions.punchHits(ore.defaultBlockState())==0,"protected ore or reinforced block: "+ore);
                h.assertTrue(!BlockInteractions.projectileBreaks(ore.defaultBlockState()),"shotgun must not destroy protected ore: "+ore);
            }
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void block_break_cancellation_is_respected(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var target=h.absolutePos(new BlockPos(3,2,5));h.getLevel().setBlockAndUpdate(target,Blocks.DIRT.defaultBlockState());
            Consumer<BlockEvent.BreakEvent> deny=e->{if(e.getPlayer()==rig.p&&e.getPos().equals(target))e.setCanceled(true);};
            MinecraftForge.EVENT_BUS.addListener(deny);
            try{h.assertTrue(!BlockInteractions.destroy(rig.p,target)&&h.getLevel().getBlockState(target).is(Blocks.DIRT),"claim/protection cancellation must veto destruction");}
            finally{MinecraftForge.EVENT_BUS.unregister(deny);}
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void shotgun_parry_explosion_breaks_only_soft_blocks(GameTestHelper h)throws Exception{
        floor(h);for(int x=1;x<=5;x++)for(int y=1;y<=3;y++)h.setBlock(x,y,6,Blocks.DIRT);
        h.setBlock(2,2,5,Blocks.OAK_LEAVES);h.setBlock(4,2,5,Blocks.OAK_LOG);h.setBlock(3,2,7,Blocks.NETHERRACK);h.setBlock(4,2,6,Blocks.DIAMOND_ORE);h.setBlock(2,2,6,Blocks.STONE);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);action(rig,"fire",2);action(rig,"punch",0);
            for(int i=0;i<4;i++)Companion.step(rig.p);
            h.assertTrue(h.getBlockState(new BlockPos(4,2,6)).is(Blocks.DIAMOND_ORE)&&h.getBlockState(new BlockPos(2,2,6)).is(Blocks.STONE),"boosted pellets must preserve ores and stone outside the smaller hard-block radius");
            h.assertTrue(h.getBlockState(new BlockPos(3,2,6)).isAir(),"actual shotgun impact must destroy dirt");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void ordinary_pellets_break_each_soft_material(GameTestHelper h)throws Exception{
        floor(h);for(Block material:List.of(Blocks.DIRT,Blocks.OAK_LOG,Blocks.OAK_PLANKS,Blocks.OAK_LEAVES,Blocks.NETHERRACK)){
            h.setBlock(3,2,6,material);
            try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
                rig.mode(true);action(rig,"fire",2);for(int i=0;i<4;i++)Companion.step(rig.p);
                h.assertTrue(h.getBlockState(new BlockPos(3,2,6)).isAir(),"ordinary pellets must break "+material);
            }
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void ejected_core_breaks_soft_wall(GameTestHelper h)throws Exception{
        floor(h);for(int x=1;x<=5;x++)for(int y=1;y<=5;y++)h.setBlock(x,y,6,Blocks.NETHERRACK);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);action(rig,"charge_on",2);
            // Advance only the weapon's charge clock; flight still goes through
            // the real projectile collision path, not a direct blast call.
            var start=rig.state().getClass().getDeclaredField("chargeStart");start.setAccessible(true);start.setLong(rig.state(),h.getLevel().getGameTime()-24);
            action(rig,"alternate",2);for(int i=0;i<8;i++)Companion.step(rig.p);
            h.assertTrue(h.getBlockState(new BlockPos(3,3,6)).isAir(),"the fired core must collide and explode through netherrack");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void core_blast_and_offhand_placement(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            h.setBlock(3,2,5,Blocks.STONE);rig.p.setItemInHand(InteractionHand.OFF_HAND,new ItemStack(Items.DIRT,2));
            rig.mode(true);action(rig,"offhand",0);
            h.assertTrue(h.getBlockState(new BlockPos(3,2,4)).is(Blocks.DIRT),"X interaction must place the real offhand block on the looked-at face");
            h.assertTrue(rig.p.getOffhandItem().getCount()==1,"offhand placement must consume the real inventory stack");
            h.assertTrue(!BlockInteractions.useOffhand(rig.p)&&rig.p.getOffhandItem().getCount()==1,"placement inside the player's collision box must be rejected without consuming an item");
            h.setBlock(4,1,4,Blocks.OAK_LOG);h.setBlock(4,2,4,Blocks.NETHERRACK);h.setBlock(4,2,5,Blocks.DIAMOND_ORE);
            BlockInteractions.blast(rig.p,h.absolutePos(new BlockPos(4,2,3)).getCenter(),2.5);
            h.assertTrue(h.getBlockState(new BlockPos(4,2,4)).isAir(),"core blast must break netherrack");
            h.assertTrue(h.getBlockState(new BlockPos(4,2,5)).is(Blocks.DIAMOND_ORE),"core blast cannot break protected ore");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void punch_reaches_three_blocks_but_not_four(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            var origin=h.absolutePos(new BlockPos(3,1,3));rig.p.setPos(origin.getX()+.5,origin.getY(),origin.getZ()+.1);rig.mode(true);
            h.setBlock(3,2,6,Blocks.OAK_LEAVES);action(rig,"punch",0);
            h.assertTrue(h.getBlockState(new BlockPos(3,2,6)).isAir(),"F must reach a block face 2.9 blocks away");
            h.setBlock(3,2,7,Blocks.OAK_LEAVES);var cooldown=rig.state().getClass().getDeclaredField("limits");cooldown.setAccessible(true);var limits=cooldown.get(rig.state());var ready=limits.getClass().getDeclaredField("punchReady");ready.setAccessible(true);ready.setLong(limits,0);action(rig,"punch",0);
            h.assertTrue(h.getBlockState(new BlockPos(3,2,7)).is(Blocks.OAK_LEAVES),"F must not reach a block 3.9 blocks away");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void blast_hard_blocks_have_half_soft_radius(GameTestHelper h)throws Exception{
        floor(h);try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            h.setBlock(3,3,4,Blocks.STONE);h.setBlock(4,3,3,Blocks.COBBLED_DEEPSLATE);h.setBlock(3,3,5,Blocks.STONE);h.setBlock(5,3,3,Blocks.DIRT);h.setBlock(2,3,3,Blocks.DIAMOND_ORE);
            BlockInteractions.blast(rig.p,h.absolutePos(new BlockPos(3,3,3)).getCenter(),2.5);
            h.assertTrue(h.getBlockState(new BlockPos(3,3,4)).isAir()&&h.getBlockState(new BlockPos(4,3,3)).isAir(),"core/parry blast must break nearby stone and deepslate");
            h.assertTrue(h.getBlockState(new BlockPos(3,3,5)).is(Blocks.STONE),"hard blocks beyond half radius must remain");
            h.assertTrue(h.getBlockState(new BlockPos(5,3,3)).isAir(),"soft blocks must retain the full blast radius");
            h.assertTrue(h.getBlockState(new BlockPos(2,3,3)).is(Blocks.DIAMOND_ORE),"blast must preserve protected ores");
        }h.succeed();
    }

    @GameTest(template="empty",timeoutTicks=100)
    public static void parried_pellet_breaks_nearby_stone(GameTestHelper h)throws Exception{
        floor(h);h.setBlock(3,2,6,Blocks.STONE);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);action(rig,"fire",2);action(rig,"punch",0);for(int i=0;i<4;i++)Companion.step(rig.p);
            h.assertTrue(h.getBlockState(new BlockPos(3,2,6)).isAir(),"actual boosted pellet must destroy stone at its impact");
        }h.succeed();
    }
    @GameTest(template="empty",timeoutTicks=100)
    public static void ejected_core_breaks_deepslate(GameTestHelper h)throws Exception{
        floor(h);for(int x=1;x<=5;x++)for(int y=1;y<=5;y++)h.setBlock(x,y,6,Blocks.COBBLED_DEEPSLATE);
        try(var rig=new MovementGameTests.PlayerRig(h,1,0)){
            rig.mode(true);action(rig,"charge_on",2);var start=rig.state().getClass().getDeclaredField("chargeStart");start.setAccessible(true);start.setLong(rig.state(),h.getLevel().getGameTime()-24);
            action(rig,"alternate",2);for(int i=0;i<8;i++)Companion.step(rig.p);
            h.assertTrue(h.getBlockState(new BlockPos(3,3,6)).isAir(),"actual fired core must destroy deepslate at impact");
        }h.succeed();
    }

}
