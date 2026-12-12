package dev.nocontent.bridge.client.mixin;
import dev.nocontent.bridge.client.BridgeClient;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.world.entity.player.Player;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Player.class)
public abstract class PlayerPoseOwner {
    @Inject(method="updatePlayerPose",at=@At("HEAD"),cancellable=true)
    private void ncPose(CallbackInfo ci){
        if((Object)this instanceof LocalPlayer p&&BridgeClient.authoritative()){BridgeClient.applyServerPose(p);ci.cancel();}
    }
}
