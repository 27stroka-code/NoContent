package dev.nocontent.bridge;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.Predicate;
import net.minecraft.world.entity.Entity;
/** Optional integration vetoes; adapters never force control over a second controller. */
public final class MovementOwnership {
    private static final CopyOnWriteArrayList<Predicate<Entity>> owners=new CopyOnWriteArrayList<>();
    private MovementOwnership(){}
    public static void registerExternalOwner(Predicate<Entity> owns){owners.add(java.util.Objects.requireNonNull(owns));}
    public static boolean available(Entity entity){for(var owns:owners)if(owns.test(entity))return false;return true;}
}
