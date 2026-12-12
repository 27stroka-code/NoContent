package dev.nocontent.bridge.server;

import net.minecraft.core.particles.DustParticleOptions;
import net.minecraft.server.level.ServerLevel;
import net.minecraft.util.Mth;
import net.minecraft.world.entity.Mob;
import net.minecraft.world.level.ClipContext;
import net.minecraft.world.phys.HitResult;
import net.minecraft.world.phys.Vec3;
import net.neoforged.bus.api.EventPriority;
import net.neoforged.neoforge.common.NeoForge;
import net.neoforged.neoforge.event.entity.living.LivingDamageEvent;
import org.joml.Vector3f;
import java.util.WeakHashMap;

/** Fresh blood heals nearby authorized controllers; never a client health request. */
final class BloodHealing {
    static final double RANGE=3;
    private static final DustParticleOptions BLOOD=new DustParticleOptions(new Vector3f(.72f,.015f,.025f),.9f);
    private final WeakHashMap<Mob,Float> healthBefore=new WeakHashMap<>();

    static void register(){
        var blood=new BloodHealing();
        NeoForge.EVENT_BUS.addListener(EventPriority.LOWEST,blood::before);
        NeoForge.EVENT_BUS.addListener(blood::after);
    }
    private void before(LivingDamageEvent.Pre event){
        if(event.getEntity() instanceof Mob mob&&!mob.level().isClientSide)healthBefore.put(mob,mob.getHealth());
    }
    private void after(LivingDamageEvent.Post event){
        if(!(event.getEntity() instanceof Mob mob)||!(mob.level() instanceof ServerLevel level))return;
        var before=healthBefore.remove(mob);if(before==null)return;
        // Actual lost health excludes absorption, rejected damage and overkill.
        float lost=Math.min(event.getNewDamage(),before-mob.getHealth());if(!Float.isFinite(lost)||lost<=0)return;
        boolean nearby=false;var box=mob.getBoundingBox();
        for(var p:level.players()){
            if(!Companion.ownsMovement(p))continue;
            Vec3 eye=p.getEyePosition();
            Vec3 contact=new Vec3(Mth.clamp(eye.x,box.minX,box.maxX),Mth.clamp(eye.y,box.minY,box.maxY),Mth.clamp(eye.z,box.minZ,box.maxZ));
            if(eye.distanceToSqr(contact)>RANGE*RANGE)continue;
            if(level.clip(new ClipContext(eye,contact,ClipContext.Block.COLLIDER,ClipContext.Fluid.NONE,p)).getType()!=HitResult.Type.MISS)continue;
            nearby=true;p.heal(lost);
        }
        // Bounded native particles: no persistent pools or per-drop entities.
        if(nearby)level.sendParticles(BLOOD,mob.getX(),mob.getY()+mob.getBbHeight()*.55,mob.getZ(),Math.min(24,8+(int)(lost*2)),box.getXsize()*.4,box.getYsize()*.25,box.getZsize()*.4,.15);
    }
}
