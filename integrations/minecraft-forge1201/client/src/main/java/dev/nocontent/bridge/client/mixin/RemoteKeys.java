package dev.nocontent.bridge.client.mixin;
import com.mojang.blaze3d.platform.InputConstants;
import dev.nocontent.bridge.client.BridgeClient;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;
/** Preserve Shift-click/Ctrl shortcuts even though the Java window has no OS focus. */
@Mixin(InputConstants.class)
public abstract class RemoteKeys {
    @Inject(method="isKeyDown",at=@At("HEAD"),cancellable=true)
    private static void ncKey(long window,int key,CallbackInfoReturnable<Boolean> ci){Boolean state=BridgeClient.remoteKey(window,key);if(state!=null)ci.setReturnValue(state);}
}
