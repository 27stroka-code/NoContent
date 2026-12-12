package dev.nocontent.bridge.server.mixin;
import dev.nocontent.bridge.server.Companion;
import net.minecraft.server.network.ServerGamePacketListenerImpl;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.network.protocol.game.ServerboundMovePlayerPacket;
import net.minecraft.network.protocol.PacketUtils;
import org.spongepowered.asm.mixin.*;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
/** Only explicitly granted live sessions use the custom motion owner. All other players retain vanilla checks. */
@Mixin(ServerGamePacketListenerImpl.class)
public abstract class MovementOwner {
    @Shadow public ServerPlayer player;
    @Inject(method="handleMovePlayer",at=@At("HEAD"),cancellable=true)
    private void ncMove(ServerboundMovePlayerPacket packet,CallbackInfo ci){
        PacketUtils.ensureRunningOnSameThread(packet,(ServerGamePacketListenerImpl)(Object)this,player.serverLevel());
        if(Companion.ownsMovement(player))ci.cancel();
    }
}
