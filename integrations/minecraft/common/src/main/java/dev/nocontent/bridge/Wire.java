package dev.nocontent.bridge;

import net.minecraft.network.RegistryFriendlyByteBuf;
import net.minecraft.network.codec.StreamCodec;
import net.minecraft.network.protocol.common.custom.CustomPacketPayload;
import net.minecraft.resources.ResourceLocation;

/** Authenticated by the existing Minecraft connection; no independent public socket. */
public record Wire(String json) implements CustomPacketPayload {
    private static boolean registered;
    private static java.util.function.Consumer<String> clientHandler;
    private static java.util.function.BiConsumer<net.minecraft.server.level.ServerPlayer,String> serverHandler;
    public static synchronized void listenClient(net.neoforged.neoforge.network.event.RegisterPayloadHandlersEvent event,java.util.function.Consumer<String> handler){clientHandler=handler;register(event);}
    public static synchronized void listenServer(net.neoforged.neoforge.network.event.RegisterPayloadHandlersEvent event,java.util.function.BiConsumer<net.minecraft.server.level.ServerPlayer,String> handler){serverHandler=handler;register(event);}
    private static void register(net.neoforged.neoforge.network.event.RegisterPayloadHandlersEvent event){
        if(registered)return;registered=true;
        event.registrar("1").optional().playBidirectional(TYPE,CODEC,(message,context)->{
            if(context.player() instanceof net.minecraft.server.level.ServerPlayer p){if(serverHandler!=null)serverHandler.accept(p,message.json());}
            else if(clientHandler!=null)clientHandler.accept(message.json());
        });
    }
    public static final Type<Wire> TYPE = new Type<>(ResourceLocation.fromNamespaceAndPath("nocontent_bridge", "control"));
    public static final StreamCodec<RegistryFriendlyByteBuf, Wire> CODEC = StreamCodec.of(
        (buf, value) -> buf.writeUtf(value.json(), 4096), buf -> new Wire(buf.readUtf(4096)));
    @Override public Type<? extends CustomPacketPayload> type() { return TYPE; }
    public static final int DASH=1, SLIDE=2, WALL_JUMP=4, SLAM=8, WEAPONS=16, PARRY=32;
    public static final int MOVEMENT_PROFILE=64;
}
