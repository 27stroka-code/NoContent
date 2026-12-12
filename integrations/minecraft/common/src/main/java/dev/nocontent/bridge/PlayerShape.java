package dev.nocontent.bridge;

import java.util.function.Predicate;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.EntityDimensions;
import net.minecraft.world.entity.Pose;
import net.neoforged.neoforge.common.NeoForge;
import net.neoforged.neoforge.event.entity.EntityEvent;

/** Shared collision dimensions on the authoritative server and predicting client. */
public final class PlayerShape {
    private static Predicate<Entity> server=e->false,client=e->false;
    private static boolean registered;
    private PlayerShape(){}
    public static synchronized void server(Predicate<Entity> active){server=active;register();}
    public static synchronized void client(Predicate<Entity> active){client=active;register();}
    private static void register(){if(!registered){registered=true;NeoForge.EVENT_BUS.addListener(PlayerShape::size);}}
    private static void size(EntityEvent.Size event){
        if(event.getPose()==Pose.CROUCHING&&(server.test(event.getEntity())||client.test(event.getEntity())))
            event.setNewSize(EntityDimensions.scalable(.6f,1f).withEyeHeight(.82f));
    }
}
