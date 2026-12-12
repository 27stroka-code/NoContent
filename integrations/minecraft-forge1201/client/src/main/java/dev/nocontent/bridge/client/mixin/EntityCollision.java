package dev.nocontent.bridge.client.mixin;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.phys.Vec3;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Invoker;

/** Collision query without footsteps, game events or other movement side effects. */
@Mixin(Entity.class)
public interface EntityCollision {
    @Invoker("collide") Vec3 ncCollide(Vec3 delta);
}
