package dev.nocontent.bridge.server.mixin;
import dev.nocontent.bridge.server.Companion;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.world.entity.MoverType;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.phys.Vec3;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Sliding keeps gravity/collision but does not inherit sneak's ledge safety. */
@Mixin(Player.class)
public abstract class SlideEdges {
    @Inject(method="updatePlayerPose",at=@At("HEAD"),cancellable=true)
    private void ncOwnedPose(CallbackInfo ci){if((Object)this instanceof ServerPlayer p&&Companion.ownsMovement(p)){Companion.applyPose(p);ci.cancel();}}
    @Inject(method="maybeBackOffFromEdge",at=@At("HEAD"),cancellable=true)
    private void ncSlideEdge(Vec3 delta,MoverType type,CallbackInfoReturnable<Vec3> ci){
        if((Object)this instanceof ServerPlayer p&&Companion.ownsMovement(p))ci.setReturnValue(delta);
    }
}
