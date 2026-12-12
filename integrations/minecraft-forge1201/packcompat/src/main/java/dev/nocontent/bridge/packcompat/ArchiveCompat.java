package dev.nocontent.bridge.packcompat;

import com.google.gson.*;
import dev.nocontent.bridge.MovementOwnership;
import net.minecraft.world.entity.Entity;
import net.minecraftforge.fml.common.Mod;
import net.minecraftforge.fml.javafmlmod.FMLJavaModLoadingContext;
import net.minecraftforge.fml.event.lifecycle.FMLLoadCompleteEvent;
import net.minecraftforge.fml.loading.FMLPaths;
import net.minecraftforge.fml.ModList;
import java.lang.reflect.Method;
import java.nio.file.*;
import java.util.*;

/** Archive-specific policy belongs here, outside the bridge and NoContent core. */
@Mod("nc_bridge_packcompat")
public final class ArchiveCompat {
    private Object wings;
    private Method getComponent,isActive;
    private boolean resolved,unavailable,reported;
    private boolean qaDone;
    public ArchiveCompat(){
        MovementOwnership.registerExternalOwner(this::ultracraftOwns);
        FMLJavaModLoadingContext.get().getModEventBus().addListener(this::loaded);
        if(Boolean.getBoolean("nocontent.worldQa"))net.minecraftforge.common.MinecraftForge.EVENT_BUS.addListener(this::qa);
    }
    private void qa(net.minecraftforge.event.TickEvent.ServerTickEvent event){
        if(qaDone||event.phase!=net.minecraftforge.event.TickEvent.Phase.END)return;
        var server=net.minecraftforge.server.ServerLifecycleHooks.getCurrentServer();
        if(server==null||server.isDedicatedServer()||!server.getWorldData().getLevelName().equals("NoContent bridge QA"))return;
        var player=server.getPlayerList().getPlayers().stream().filter(p->p.getGameProfile().getName().equals("NoContentQA")&&p.isAlive()).findFirst().orElse(null);
        if(player==null)return;qaDone=true;
        try{
            ultracraftOwns(player);if(wings==null||unavailable)throw new IllegalStateException("Ultracraft API unresolved");
            var component=getComponent.invoke(wings,player);
            var setter=Class.forName("absolutelyaya.ultracraft.components.player.IWingDataComponent").getMethod("setActive",boolean.class);
            boolean original=Boolean.TRUE.equals(isActive.invoke(component));
            try{
                setter.invoke(component,true);if(MovementOwnership.available(player))throw new IllegalStateException("two movement owners");
                setter.invoke(component,false);if(!MovementOwnership.available(player))throw new IllegalStateException("bridge movement not released");
            }finally{setter.invoke(component,original);}
            long entities=net.minecraft.core.registries.BuiltInRegistries.ENTITY_TYPE.keySet().stream().filter(id->!id.getNamespace().equals("minecraft")).count();
            long blocks=net.minecraft.core.registries.BuiltInRegistries.BLOCK.keySet().stream().filter(id->!id.getNamespace().equals("minecraft")).count();
            if(entities<10||blocks<50)throw new IllegalStateException("content registries missing");
            System.out.println("[NoContent pack QA] movement_ownership=PASS modded_entity_types="+entities+" modded_blocks="+blocks);
        }catch(ReflectiveOperationException invalid){throw new IllegalStateException("Pack ownership QA failed",invalid);}
    }
    private boolean ultracraftOwns(Entity entity){
        if(!resolved){
            resolved=true;
            try{
                var components=Class.forName("absolutelyaya.ultracraft.components.UltraComponents");
                wings=components.getField("WING_DATA").get(null);
                getComponent=wings.getClass().getMethod("get",Object.class);
                isActive=Class.forName("absolutelyaya.ultracraft.components.player.IWingDataComponent").getMethod("isActive");
            }catch(ClassNotFoundException absent){return false;}
            catch(ReflectiveOperationException|LinkageError invalid){unavailable=true;}
        }
        if(unavailable){if(!reported){reported=true;System.err.println("[NoContent pack] Ultracraft movement API unavailable; bridge controller disabled to prevent two movement owners.");}return true;}
        if(wings==null)return false;
        try{return Boolean.TRUE.equals(isActive.invoke(getComponent.invoke(wings,entity)));}
        catch(ReflectiveOperationException|RuntimeException invalid){unavailable=true;return true;}
    }
    private void loaded(FMLLoadCompleteEvent event){event.enqueueWork(()->{
        try{
            JsonObject report=new JsonObject();report.addProperty("schema",1);
            report.addProperty("minecraft","1.20.1");report.addProperty("loader","forge");
            report.addProperty("loaderVersion",ModList.get().getModContainerById("forge").orElseThrow().getModInfo().getVersion().toString());
            report.addProperty("movementPolicy","Ultracraft active wings own movement; otherwise negotiated NoContent controller");
            JsonObject loaded=new JsonObject();for(var mod:ModList.get().getMods())loaded.addProperty(mod.getModId(),mod.getVersion().toString());
            // Connector exposes Fabric-only libraries through FabricLoader rather than Forge ModList.
            try{
                var loader=Class.forName("net.fabricmc.loader.api.FabricLoader").getMethod("getInstance").invoke(null);
                var mods=(Collection<?>)loader.getClass().getMethod("getAllMods").invoke(loader);
                for(var mod:mods){var metadata=mod.getClass().getMethod("getMetadata").invoke(mod);var type=Class.forName("net.fabricmc.loader.api.metadata.ModMetadata");loaded.addProperty(type.getMethod("getId").invoke(metadata).toString(),type.getMethod("getVersion").invoke(metadata).toString());}
            }catch(ReflectiveOperationException|LinkageError ignored){report.addProperty("fabricInventory","not exposed");}
            report.add("loadedMods",loaded);
            var root=FMLPaths.GAMEDIR.get().resolve("config");Files.createDirectories(root);
            var staged=root.resolve("nocontent-pack-status.json.tmp");Files.writeString(staged,new GsonBuilder().setPrettyPrinting().create().toJson(report));
            Files.move(staged,root.resolve("nocontent-pack-status.json"),StandardCopyOption.REPLACE_EXISTING);
            System.out.println("[NoContent pack] addon loaded; registered mod IDs="+loaded.size());
        }catch(Exception invalid){System.err.println("[NoContent pack] status report unavailable: "+invalid.getClass().getSimpleName());}
    });}
}
