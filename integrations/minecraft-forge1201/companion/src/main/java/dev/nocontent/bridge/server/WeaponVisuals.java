package dev.nocontent.bridge.server;

import com.mojang.math.Transformation;
import net.minecraft.nbt.*;
import net.minecraft.server.level.*;
import net.minecraft.world.entity.*;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.phys.Vec3;
import org.joml.Vector3f;
import org.joml.Quaternionf;
import java.util.*;

/** Vanilla display packets: observers do not need the NoContent client or assets. */
final class WeaponVisuals {
    static List<Effect> beam(ServerPlayer owner,Vec3 from,Vec3 to,int weapon,boolean charged){
        double length=from.distanceTo(to);
        if(length<.01)return List.of();
        var result=new ArrayList<Effect>(2);
        boolean rail=weapon==3;
        String kind=rail?"rail":"revolver";
        int life=rail?5:charged?4:3;
        Vec3 middle=from.lerp(to,.5),direction=to.subtract(from).normalize();
        if(rail||charged)add(result,new Effect(owner.serverLevel(),kind+"_halo",middle,direction,
            Blocks.LIGHT_BLUE_STAINED_GLASS,rail?.20f:.085f,(float)length,life,false));
        add(result,new Effect(owner.serverLevel(),kind,middle,direction,Blocks.WHITE_CONCRETE,
            rail?.065f:charged?.04f:.025f,(float)length,life,false));
        return result;
    }

    static Effect projectile(ServerPlayer owner,Vec3 position,Vec3 velocity,int life,boolean core){
        var effect=new Effect(owner.serverLevel(),core?"core":"pellet",position,velocity.normalize(),
            core?Blocks.ORANGE_CONCRETE:Blocks.YELLOW_CONCRETE,core?.16f:.055f,core?.24f:.32f,life+4,true);
        return owner.serverLevel().addFreshEntity(effect)?effect:null;
    }

    private static void add(List<Effect> result,Effect effect){if(effect.level().addFreshEntity(effect))result.add(effect);}

    /** Server-only subclass with a vanilla entity type and vanilla synchronized data. */
    static final class Effect extends Display.BlockDisplay {
        private int remaining;
        private final boolean moving;
        private boolean boosted;
        private final float width,length;
        private final Block material;
        Effect(ServerLevel level,String kind,Vec3 position,Vec3 direction,Block material,float width,float length,int life,boolean moving){
            super(EntityType.BLOCK_DISPLAY,level);
            this.remaining=life;this.moving=moving;this.width=width;this.length=length;this.material=material;
            noPhysics=true;setNoGravity(true);setInvulnerable(true);setSilent(true);
            addTag("nocontent_weapon_visual");addTag("nocontent_"+kind);
            setPos(position);geometry(direction);
        }
        private void geometry(Vec3 direction){
            var rotation=new Quaternionf().rotationTo(0,0,1,(float)direction.x,(float)direction.y,(float)direction.z);
            float w=boosted?.085f:width,l=boosted?.65f:length;
            // A block model spans [0,1]^3; center it before rotating along the shot.
            var center=new Vector3f(-w/2,-w/2,-l/2).rotate(rotation);
            var transform=new Transformation(center,rotation,new Vector3f(w,w,l),new Quaternionf());
            var data=new CompoundTag();
            data.put("block_state",NbtUtils.writeBlockState((boosted?Blocks.ORANGE_CONCRETE:material).defaultBlockState()));
            data.put("transformation",Transformation.EXTENDED_CODEC.encodeStart(NbtOps.INSTANCE,transform).getOrThrow(false,message->{throw new IllegalStateException(message);}));
            var brightness=new CompoundTag();brightness.putInt("block",15);brightness.putInt("sky",15);data.put("brightness",brightness);
            data.putFloat("view_range",2);data.putFloat("shadow_radius",0);data.putFloat("shadow_strength",0);
            data.putFloat("width",moving?2:l+2);data.putFloat("height",moving?2:l+2);
            data.putInt("teleport_duration",moving?1:0);
            readAdditionalSaveData(data);
        }
        void follow(Vec3 position,Vec3 velocity,boolean parried){
            if(isRemoved())return;
            if(parried&&!boosted){boosted=true;addTag("nocontent_boosted");geometry(velocity.normalize());}
            setPos(position);
        }
        // A close impact can occur before the first tracking update. Leave two
        // ticks for clients to receive and display its final flight segment.
        void finish(){remaining=Math.min(remaining,2);}
        @Override public void tick(){super.tick();if(--remaining<=0)discard();}
        @Override public boolean shouldBeSaved(){return false;}
    }
}
