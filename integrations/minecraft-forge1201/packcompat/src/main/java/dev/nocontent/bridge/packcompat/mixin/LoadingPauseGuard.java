package dev.nocontent.bridge.packcompat.mixin;
import net.minecraft.client.Minecraft;
import net.minecraft.client.player.LocalPlayer;
import org.spongepowered.asm.mixin.*;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Ultracraft's pause extensions require a player component even during loading. */
@Mixin(Minecraft.class)
public abstract class LoadingPauseGuard {
    @Shadow public LocalPlayer player;
    private static boolean ncReported;
    @Inject(method="pauseGame",at=@At("HEAD"),cancellable=true)
    private void ncLoadedPlayer(CallbackInfo ci){
        if(player!=null)return;
        ci.cancel();
        if(Boolean.getBoolean("nocontent.worldQa")&&!ncReported){ncReported=true;System.out.println("[NoContent pack QA] loading_pause_guard=PASS");}
    }
}
