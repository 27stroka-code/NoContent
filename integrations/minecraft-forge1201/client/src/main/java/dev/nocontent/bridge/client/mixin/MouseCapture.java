package dev.nocontent.bridge.client.mixin;
import dev.nocontent.bridge.client.BridgeClient;
import net.minecraft.client.MouseHandler;
import org.spongepowered.asm.mixin.*;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
@Mixin(MouseHandler.class)
public abstract class MouseCapture {
    @Shadow private boolean mouseGrabbed;
    @Inject(method="grabMouse",at=@At("HEAD"),cancellable=true)
    private void ncGrab(CallbackInfo ci){if(BridgeClient.remoteInputAttached()){mouseGrabbed=true;ci.cancel();}}
    @Inject(method="releaseMouse",at=@At("HEAD"),cancellable=true)
    private void ncRelease(CallbackInfo ci){if(BridgeClient.remoteInputAttached()){mouseGrabbed=false;ci.cancel();}}
}
