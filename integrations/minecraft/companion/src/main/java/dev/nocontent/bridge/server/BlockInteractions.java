package dev.nocontent.bridge.server;

import net.minecraft.core.BlockPos;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.tags.BlockTags;
import net.minecraft.world.InteractionHand;
import net.minecraft.world.item.ItemStack;
import net.minecraft.world.item.Items;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.phys.*;
import net.neoforged.neoforge.common.CommonHooks;
import net.neoforged.neoforge.common.Tags;

/** Explicit material policies; no unrestricted explosions or client-chosen blocks. */
final class BlockInteractions {
    static int punchHits(BlockState state){
        if(state.is(Tags.Blocks.ORES)&&!state.is(Tags.Blocks.ORES_COAL)&&!state.is(Tags.Blocks.ORES_LAPIS))return 0;
        String id=BuiltInRegistries.BLOCK.getKey(state.getBlock()).getPath();
        if(state.is(Blocks.GILDED_BLACKSTONE)||(id.endsWith("_ore")&&!state.is(Tags.Blocks.ORES_COAL)&&!state.is(Tags.Blocks.ORES_LAPIS)))return 0;
        if(state.is(Blocks.GRAVEL)||state.is(Blocks.CALCITE))return 1;
        if(state.is(BlockTags.LEAVES)||wood(state)||state.is(Blocks.CRAFTING_TABLE))return 1;
        if(id.contains("deepslate")&&!state.is(Blocks.REINFORCED_DEEPSLATE))return 3;
        if(state.is(Tags.Blocks.ORES_COAL)||state.is(Tags.Blocks.ORES_LAPIS)||state.is(BlockTags.DIRT)||state.is(Blocks.STONE)||state.is(Blocks.COBBLESTONE)||state.is(Blocks.MOSSY_COBBLESTONE)||state.is(Blocks.NETHERRACK)||state.is(Blocks.ANDESITE)||state.is(Blocks.POLISHED_ANDESITE)||state.is(Blocks.DIORITE)||state.is(Blocks.POLISHED_DIORITE)||state.is(Blocks.BASALT)||state.is(Blocks.POLISHED_BASALT)||state.is(Blocks.SMOOTH_BASALT)||state.is(Tags.Blocks.END_STONES)||id.contains("tuff")||id.contains("blackstone")||id.contains("sandstone"))return 2;
        return 0;
    }
    static boolean projectileBreaks(BlockState state){
        return !state.is(Tags.Blocks.ORES)&&(state.is(BlockTags.DIRT)||state.is(BlockTags.LOGS)||state.is(BlockTags.PLANKS)||state.is(BlockTags.LEAVES)||state.is(BlockTags.WOODEN_STAIRS)||state.is(BlockTags.WOODEN_SLABS)||state.is(BlockTags.WOODEN_FENCES)||state.is(BlockTags.WOODEN_DOORS)||state.is(BlockTags.WOODEN_TRAPDOORS)||state.is(Blocks.NETHERRACK));
    }
    static boolean wood(BlockState state){return state.is(BlockTags.LOGS)||state.is(BlockTags.PLANKS)||state.is(BlockTags.WOODEN_STAIRS)||state.is(BlockTags.WOODEN_SLABS)||state.is(BlockTags.WOODEN_FENCES)||state.is(BlockTags.WOODEN_DOORS)||state.is(BlockTags.WOODEN_TRAPDOORS);}
    static boolean hardProjectileBreaks(BlockState state){
        if(state.is(Tags.Blocks.ORES)||state.is(Blocks.REINFORCED_DEEPSLATE)||state.is(Blocks.GILDED_BLACKSTONE))return false;
        String id=BuiltInRegistries.BLOCK.getKey(state.getBlock()).getPath();if(id.endsWith("_ore"))return false;
        return state.is(BlockTags.BASE_STONE_OVERWORLD)||state.is(BlockTags.STONE_BRICKS)||state.is(Blocks.COBBLESTONE)||state.is(Blocks.MOSSY_COBBLESTONE)||state.is(Blocks.SMOOTH_STONE)||id.contains("deepslate")||state.is(Blocks.POLISHED_ANDESITE)||state.is(Blocks.POLISHED_DIORITE)||state.is(Blocks.POLISHED_GRANITE);
    }
    static boolean destroy(ServerPlayer p,BlockPos pos){
        var level=p.serverLevel();if(!level.hasChunkAt(pos)||!level.mayInteract(p,pos)||!p.getAbilities().mayBuild||p.blockActionRestricted(level,pos,p.gameMode.getGameModeForPlayer()))return false;
        BlockState state=level.getBlockState(pos);
        if(state.isAir()||state.hasBlockEntity()||state.getDestroySpeed(level,pos)<0)return false;
        var event=CommonHooks.fireBlockBreak(level,p.gameMode.getGameModeForPlayer(),p,pos,state);if(event.isCanceled())return false;
        if(!level.destroyBlock(pos,false,p))return false;
        if(!p.isCreative())Block.dropResources(state,level,pos,null,p,new ItemStack(Items.IRON_PICKAXE));
        return true;
    }
    static void blast(ServerPlayer p,Vec3 center,double radius){
        var level=p.serverLevel();int r=(int)Math.ceil(radius);BlockPos origin=BlockPos.containing(center);
        var candidates=new java.util.ArrayList<BlockPos>();
        for(BlockPos pos:BlockPos.betweenClosed(origin.offset(-r,-r,-r),origin.offset(r,r,r)))
            if(level.hasChunkAt(pos)){var state=level.getBlockState(pos);double distance=pos.getCenter().distanceToSqr(center);if((projectileBreaks(state)&&distance<=radius*radius)||(hardProjectileBreaks(state)&&distance<=radius*radius*.25))candidates.add(pos.immutable());}
        for(int pass=0;pass<=r*2&&!candidates.isEmpty();pass++){
            boolean changed=false;
            for(var it=candidates.iterator();it.hasNext();){
                BlockPos pos=it.next();var ray=level.clip(new net.minecraft.world.level.ClipContext(center,pos.getCenter(),net.minecraft.world.level.ClipContext.Block.COLLIDER,net.minecraft.world.level.ClipContext.Fluid.NONE,p));
                if(ray.getType()==HitResult.Type.MISS||ray.getBlockPos().equals(pos)){changed|=destroy(p,pos);it.remove();}
            }
            if(!changed)break;
        }
    }

    static boolean useOffhand(ServerPlayer p){
        ItemStack stack=p.getOffhandItem();if(stack.isEmpty())return false;
        var result=p.pick(p.blockInteractionRange(),0,false);if(!(result instanceof BlockHitResult hit)||result.getType()!=HitResult.Type.BLOCK||!p.canInteractWithBlock(hit.getBlockPos(),0))return false;
        var used=p.gameMode.useItemOn(p,p.serverLevel(),stack,InteractionHand.OFF_HAND,hit);
        p.inventoryMenu.broadcastChanges();if(used.consumesAction())p.swing(InteractionHand.OFF_HAND,true);
        return used.consumesAction();
    }
    static final class PunchProgress {
        private BlockPos target;private BlockState original;private int hits;private long expires;
        private ServerPlayer owner;
        void clear(){if(owner!=null&&target!=null)owner.serverLevel().destroyBlockProgress(owner.getId(),target,-1);target=null;original=null;hits=0;owner=null;}
        boolean hit(ServerPlayer p,BlockHitResult hit){
            BlockPos pos=hit.getBlockPos();if(!p.canInteractWithBlock(pos,0))return false;
            BlockState state=p.level().getBlockState(pos);int required=punchHits(state);if(required==0){clear();return false;}
            long tick=p.serverLevel().getGameTime();
            if(target==null||!target.equals(pos)||!state.equals(original)||tick>expires){clear();owner=p;target=pos.immutable();original=state;}
            expires=tick+80;++hits;
            if(hits>=required){boolean broken=destroy(p,pos);clear();return broken;}
            p.serverLevel().destroyBlockProgress(p.getId(),pos,Math.min(9,hits*10/required));
            var sound=state.getSoundType(p.level(),pos,p);p.serverLevel().playSound(null,pos,sound.getHitSound(),net.minecraft.sounds.SoundSource.PLAYERS,.6f,1);
            return false;
        }
    }
}
