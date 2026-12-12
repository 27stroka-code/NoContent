package dev.nocontent.bridge.client;
import net.minecraftforge.fml.common.Mod;
import net.minecraftforge.api.distmarker.Dist;
import net.minecraftforge.fml.DistExecutor;
@Mod("nc_bridge_client")
public final class BridgeClientMod {
 public BridgeClientMod(){DistExecutor.safeRunWhenOn(Dist.CLIENT,()->BridgeClient::new);}
}
