package dev.nocontent.bridge.server.mixin;
import dev.nocontent.bridge.server.Companion;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.world.phys.Vec3;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** The companion owns collision-aware travel and its bounded movement-step budget. */
@Mixin(net.minecraft.world.entity.player.Player.class)
public abstract class ServerMotionOwner {
    @Inject(method="travel",at=@At("HEAD"),cancellable=true)
    private void ncTravel(Vec3 input,CallbackInfo ci){
        if((Object)this instanceof ServerPlayer p&&Companion.ownsMovement(p))ci.cancel();
    }
}
