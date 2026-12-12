package dev.nocontent.bridge.server.mixin;
import dev.nocontent.bridge.server.Companion;
import net.minecraft.world.entity.projectile.Projectile;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
@Mixin(Projectile.class)
public abstract class ProjectileTick {
 @Inject(method="tick",at=@At("HEAD")) private void ncTick(CallbackInfo ci){Companion.projectileTick((Projectile)(Object)this);}
}
