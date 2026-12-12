package dev.nocontent.bridge.server.mixin;
import java.util.UUID;
import net.minecraft.core.Direction;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.projectile.ShulkerBullet;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;
@Mixin(ShulkerBullet.class)
public interface ShulkerTarget {
    @Accessor("finalTarget") Entity ncTarget();
    @Accessor("finalTarget") void ncTarget(Entity target);
    @Accessor("targetId") void ncTargetId(UUID id);
    @Invoker("selectNextMoveDirection") void ncChooseDirection(Direction.Axis axis);
}
