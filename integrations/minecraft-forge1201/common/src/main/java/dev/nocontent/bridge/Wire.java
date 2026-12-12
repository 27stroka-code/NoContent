package dev.nocontent.bridge;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.network.Connection;
import net.minecraft.network.FriendlyByteBuf;
import net.minecraftforge.network.NetworkRegistry;
import net.minecraftforge.network.simple.SimpleChannel;
import net.minecraftforge.network.PacketDistributor;
/** Version adapter only. Optional channel never grants server abilities by itself. */
public record Wire(String json) {
 public static final int DASH=1,SLIDE=2,WALL_JUMP=4,SLAM=8,WEAPONS=16,PARRY=32,MOVEMENT_PROFILE=64;
 public static final ResourceLocation TYPE=new ResourceLocation("nocontent_bridge","control");
 private static java.util.function.Consumer<String> clientHandler=j->{};
 private static java.util.function.BiConsumer<ServerPlayer,String> serverHandler=(p,j)->{};
 private static final SimpleChannel CHANNEL=NetworkRegistry.ChannelBuilder.named(TYPE).networkProtocolVersion(()->"1")
  .clientAcceptedVersions(Wire::compatible).serverAcceptedVersions(Wire::compatible).simpleChannel();
 private static boolean registered;
 private static boolean compatible(String v){return v.equals("1")||v.equals(NetworkRegistry.ABSENT)||v.equals(NetworkRegistry.ACCEPTVANILLA);}
 private static synchronized void init(){if(registered)return;registered=true;
  CHANNEL.registerMessage(0,Wire.class,(m,b)->b.writeUtf(m.json,4096),b->new Wire(b.readUtf(4096)),(m,supplier)->{
   var ctx=supplier.get();var sender=ctx.getSender();
   ctx.enqueueWork(()->{if(sender!=null)serverHandler.accept(sender,m.json);else clientHandler.accept(m.json);});ctx.setPacketHandled(true);
  });
 }
 public static synchronized void listenClient(java.util.function.Consumer<String> handler){clientHandler=handler;init();}
 public static synchronized void listenServer(java.util.function.BiConsumer<ServerPlayer,String> handler){serverHandler=handler;init();}
 public static boolean present(Connection connection){return connection!=null&&connection.channel()!=null&&CHANNEL.isRemotePresent(connection);}
 public static void toServer(Wire m){CHANNEL.sendToServer(m);}
 public static void toPlayer(ServerPlayer p,Wire m){CHANNEL.send(PacketDistributor.PLAYER.with(()->p),m);}
}
