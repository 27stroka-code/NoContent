package dev.nocontent.bridge.server;

import dev.nocontent.bridge.server.mixin.*;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.world.entity.projectile.*;
import net.minecraft.world.level.ClipContext;
import net.minecraft.world.phys.*;

/** Redirects the actual Minecraft entity; its native damage, payload and lifetime remain intact. */
final class WorldProjectileParry {
    private static final double REACH=3.1;
    static boolean eligible(Projectile shot){
        if(shot.isRemoved()||shot instanceof FishingHook||shot.getDeltaMovement().lengthSqr()<1e-6)return false;
        return !(shot instanceof AbstractArrow arrow)||( !arrow.isNoPhysics()&&!((ArrowFlight)arrow).ncInGround());
    }
    static boolean reflect(ServerPlayer p,Projectile shot,boolean swept){
        if(shot.level()!=p.level()||!eligible(shot))return false;
        Vec3 eye=p.getEyePosition(),start=shot.position(),at=start;
        if(swept){
            Vec3 velocity=shot.getDeltaMovement();if(velocity.length()>16)velocity=velocity.normalize().scale(16);
            Vec3 end=p.level().clip(new ClipContext(start,start.add(velocity),ClipContext.Block.COLLIDER,ClipContext.Fluid.NONE,p)).getLocation();
            Vec3 segment=end.subtract(start);double length=segment.lengthSqr();
            if(length>1e-9)at=start.add(segment.scale(Math.clamp(eye.subtract(start).dot(segment)/length,0,1)));
        }
        Vec3 offset=at.subtract(eye);if(offset.lengthSqr()>REACH*REACH)return false;
        Vec3 facing=offset.lengthSqr()<.0025?start.subtract(eye):offset;
        if(facing.lengthSqr()>.0025&&facing.normalize().dot(p.getLookAngle())<.7)return false;
        var wall=p.level().clip(new ClipContext(eye,at,ClipContext.Block.COLLIDER,ClipContext.Fluid.NONE,p));
        if(wall.getType()!=HitResult.Type.MISS&&wall.getLocation().distanceToSqr(at)>1e-6)return false;
        double speed=Math.clamp(shot.getDeltaMovement().length()*1.5,2,6);var oldOwner=shot.getOwner();
        if(!shot.deflect(ProjectileDeflection.AIM_DEFLECT,p,p,true))return false;
        if(shot instanceof ShulkerBullet bullet){
            var target=(ShulkerTarget)bullet;
            var returning=oldOwner!=p&&oldOwner!=null&&oldOwner.isAlive()?oldOwner:null;
            target.ncTarget(returning);target.ncTargetId(null);if(returning!=null)target.ncChooseDirection(null);
        }
        shot.setPos(at);Vec3 direction=p.getLookAngle();shot.shoot(direction.x,direction.y,direction.z,(float)speed,0);
        shot.hurtMarked=true;shot.hasImpulse=true;MovementVisuals.parry(p,at);return true;
    }
    static boolean nearby(ServerPlayer p){
        var shots=p.level().getEntitiesOfClass(Projectile.class,new AABB(p.getEyePosition(),p.getEyePosition()).inflate(REACH),WorldProjectileParry::eligible);
        shots.sort(java.util.Comparator.comparingDouble(s->s.position().distanceToSqr(p.getEyePosition())));
        for(var shot:shots)if(reflect(p,shot,false))return true;
        return false;
    }
}
