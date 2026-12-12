package dev.nocontent.bridge.server;

import net.minecraft.core.particles.DustParticleOptions;
import net.minecraft.server.level.ServerLevel;
import net.minecraft.util.Mth;
import net.minecraft.world.entity.Mob;
import net.minecraft.world.level.ClipContext;
import net.minecraft.world.phys.HitResult;
import net.minecraft.world.phys.Vec3;
import net.minecraftforge.eventbus.api.EventPriority;
import net.minecraftforge.common.MinecraftForge;
import net.minecraftforge.event.entity.living.LivingDamageEvent;
import org.joml.Vector3f;
import java.util.WeakHashMap;

/** Fresh blood heals nearby authorized controllers; never a client health request. */
final class BloodHealing {
    static final double RANGE=3;
    private static final DustParticleOptions BLOOD=new DustParticleOptions(new Vector3f(.72f,.015f,.025f),.9f);
    private static final WeakHashMap<Mob,Receipt> pending=new WeakHashMap<>();
    private record Receipt(float health,float requested){}

    static void register(){
        var blood=new BloodHealing();
        MinecraftForge.EVENT_BUS.addListener(EventPriority.LOWEST,blood::before);
        MinecraftForge.EVENT_BUS.addListener((net.minecraftforge.event.TickEvent.ServerTickEvent event)->{if(event.phase==net.minecraftforge.event.TickEvent.Phase.END)flush();});

    }
    private void before(LivingDamageEvent event){
        if(!(event.getEntity() instanceof Mob mob)||!(mob.level() instanceof ServerLevel level))return;
        float requested=event.getAmount();if(!Float.isFinite(requested)||requested<=0)return;
        var previous=pending.get(mob);pending.put(mob,new Receipt(previous==null?mob.getHealth():previous.health,requested+(previous==null?0:previous.requested)));
    }
    // Forge 1.20 has no post-damage event. Inspect the actual result at tick end,
    // excluding late cancellation, absorption and overkill instead of healing a prediction.
    static void flush(){
        var receipts=new java.util.ArrayList<>(pending.entrySet());pending.clear();
        for(var entry:receipts){var mob=entry.getKey();if(mob==null||!(mob.level() instanceof ServerLevel level))continue;
        var receipt=entry.getValue();float lost=Math.min(receipt.requested,receipt.health-mob.getHealth());if(!Float.isFinite(lost)||lost<=0)continue;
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
}
