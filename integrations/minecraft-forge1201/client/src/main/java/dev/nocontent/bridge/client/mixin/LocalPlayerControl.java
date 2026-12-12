package dev.nocontent.bridge.client.mixin;
import dev.nocontent.bridge.client.BridgeClient;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.world.entity.MoverType;
import net.minecraft.world.phys.Vec3;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
@Mixin(LocalPlayer.class)
public abstract class LocalPlayerControl {
    @Inject(method="sendPosition",at=@At("HEAD"),cancellable=true)
    private void ncPosition(CallbackInfo ci){if(BridgeClient.authoritative())ci.cancel();}
    @Inject(method="move",at=@At("HEAD"),cancellable=true)
    private void ncMove(MoverType type,Vec3 movement,CallbackInfo ci){if(BridgeClient.authoritative())ci.cancel();}
}
