package dev.nocontent.bridge.server;
import net.minecraft.core.particles.*;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.sounds.*;
import net.minecraft.world.phys.Vec3;
import org.joml.Vector3f;

/** Bounded world-space effects visible through ordinary Minecraft packets. */
final class MovementVisuals {
    static final DustParticleOptions YELLOW=new DustParticleOptions(new Vector3f(1,253/255f,114/255f),.65f);
    static final DustParticleOptions CYAN=new DustParticleOptions(new Vector3f(.15f,.8f,1),.65f);
    static void movement(ServerPlayer p,boolean slide,boolean dash,Vec3 velocity){
        Vec3 direction=new Vec3(velocity.x,0,velocity.z).normalize();if(direction.lengthSqr()<.01)return;
        Vec3 feet=p.position();var level=p.serverLevel();
        if(slide){
            Vec3 side=new Vec3(direction.z,0,-direction.x).scale(.34);
            for(int sign:new int[]{-1,1}){Vec3 at=feet.add(side.scale(sign)).add(0,.12,0);level.sendParticles(YELLOW,at.x,at.y,at.z,3,.12,.05,.12,.01);}
            Vec3 rear=feet.subtract(direction.scale(.45)).add(0,.15,0);
            level.sendParticles(ParticleTypes.LARGE_SMOKE,rear.x,rear.y,rear.z,2,.35,.15,.35,.008);
        }else if(dash)level.sendParticles(CYAN,feet.x,feet.y+.6,feet.z,3,.18,.3,.18,.01);
    }
    static void wallJump(ServerPlayer p){var at=p.position().add(0,.6,0);p.serverLevel().sendParticles(ParticleTypes.CLOUD,at.x,at.y,at.z,6,.15,.25,.15,.04);}
    static void parry(ServerPlayer p,Vec3 at){
        p.serverLevel().sendParticles(ParticleTypes.FLASH,at.x,at.y,at.z,1,0,0,0,0);
        p.serverLevel().sendParticles(ParticleTypes.ELECTRIC_SPARK,at.x,at.y,at.z,12,.18,.18,.18,.2);
        p.serverLevel().playSound(null,p.blockPosition(),SoundEvents.ANVIL_LAND,SoundSource.PLAYERS,.3f,2);
    }
    static void muzzle(ServerPlayer p,int weapon,Vec3 direction){
        Vec3 at=p.getEyePosition().add(direction.scale(.6)).add(0,-.15,0);var level=p.serverLevel();
        level.sendParticles(weapon==3?CYAN:YELLOW,at.x,at.y,at.z,4,.07,.07,.07,.01);
        if(weapon==2)level.sendParticles(ParticleTypes.SMOKE,at.x,at.y,at.z,6,.18,.1,.18,.018);
    }
    static void impact(ServerPlayer p,Vec3 at,boolean shotgun){
        var level=p.serverLevel();level.sendParticles(ParticleTypes.ELECTRIC_SPARK,at.x,at.y,at.z,shotgun?4:8,.12,.12,.12,.12);
        if(shotgun)level.sendParticles(ParticleTypes.SMOKE,at.x,at.y,at.z,3,.12,.12,.12,.015);
        else level.sendParticles(YELLOW,at.x,at.y,at.z,3,.07,.07,.07,.01);
    }
}
