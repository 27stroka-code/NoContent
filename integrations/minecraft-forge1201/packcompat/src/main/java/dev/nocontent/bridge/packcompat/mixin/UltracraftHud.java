package dev.nocontent.bridge.packcompat.mixin;
import dev.nocontent.bridge.client.BridgeClient;
import org.spongepowered.asm.mixin.*;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Native HUD returns immediately when the NoContent controller releases input. */
@Pseudo
@Mixin(targets="absolutelyaya.ultracraft.client.rendering.UltraHudRenderer",remap=false)
public abstract class UltracraftHud {
    @Inject(method={"render","renderExtras"},at=@At("HEAD"),cancellable=true,remap=false)
    private void ncHudOwner(CallbackInfo ci){if(BridgeClient.authoritative())ci.cancel();}
}
